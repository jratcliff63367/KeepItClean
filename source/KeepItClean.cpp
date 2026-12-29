/** @file Bounded review and immediate fallback. All queue access uses one short-lived lock. */
#include "Budget.h"
#include "Dictionary.h"
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <utf8proc.h>

namespace keepitclean
{
Result result(uint64_t id, Status status, Reason reason, std::string_view body)
{
    Result out{};
    out.id = id;
    if (body.size() > 512)
    {
        out.reason = Reason::eUnsafe;
        return out;
    }
    out.status = status;
    out.reason = reason;
    out.size = static_cast<uint32_t>(body.size());
    if (!body.empty())
        std::memcpy(out.text, body.data(), body.size());
    return out;
}

namespace
{
/// Owns one immutable configuration and a bounded worker mailbox.
class Filter final : public KeepItClean
{
  public:
    /// @brief Copy the host profile before starting the worker.
    /// @param c Validated settings. Only the constructor borrows host pointers.
    explicit Filter(Config c)
        : m_prompt(c.prompt ? c.prompt : ""), m_config(c), m_detector(c.vocabularyHex),
          m_dictionary(c.replacements, m_detector), m_ready(c.capacity),
          m_slots(c.mode == Mode::eDictionaryOnly ? 0 : c.maxConcurrentInference)
    {
        m_config.prompt = m_prompt.c_str();
        m_config.vocabularyHex = nullptr;
        m_config.budgetPath = nullptr;
        m_config.replacements = nullptr;
        if (c.budgetPath)
            for (size_t i = 0; i < m_slots.size(); ++i)
                m_slots[i].openShared(std::string(c.budgetPath) + "." + std::to_string(i));
        try
        {
            for (size_t i = 0; i < m_slots.size(); ++i)
                m_workers.emplace_back(&Filter::_work, this);
        }
        catch (...)
        {
            _stop();
            throw;
        }
    }

    /// @copydoc KeepItClean::mayContainProfanity
    bool mayContainProfanity(const char* text, uint32_t size) const noexcept override
    {
        try
        {
            return !text || size > 512 || !valid({text, size}) || !m_detector.scan({text, size}).empty();
        }
        catch (...)
        {
            return true;
        }
    }

    /// @copydoc KeepItClean::replace
    Result replace(const char* text, uint32_t size) noexcept override
    {
        try
        {
            if (!text || size > 512 || !valid({text, size}))
                return result(0, Status::eReject, Reason::eInvalid);
            std::string_view body(text, size);
            auto spans = m_detector.scan(body);
            if (spans.empty())
                return result(0, Status::ePass, Reason::eNone, body);
            std::lock_guard<std::mutex> lock(m_lock);
            return m_dictionary.apply(0, body, spans, Reason::eNone);
        }
        catch (...)
        {
            return result(0, Status::eReject, Reason::eUnsafe);
        }
    }

    /// @copydoc KeepItClean::submit
    Result submit(uint64_t id, const char* text, uint32_t size) noexcept override
    {
        try
        {
            auto deadline = Clock::now() + std::chrono::milliseconds(m_config.timeoutMs);
            if (!text || size > 512 || !valid({text, size}))
                return result(id, Status::eReject, Reason::eInvalid);
            std::string_view body(text, size);
            auto spans = m_detector.scan(body);
            std::lock_guard<std::mutex> lock(m_lock);
            if (m_ids.count(id))
                return result(id, Status::eReject, Reason::eInvalid);
            if (spans.empty())
                return result(id, Status::ePass, Reason::eNone, body);
            if (m_config.mode == Mode::eDictionaryOnly)
                return m_dictionary.apply(id, body, spans, Reason::eNone);
            int slot = -1;
            if (m_config.mode == Mode::eLlmPreferred)
            {
                if (m_ids.size() >= m_config.capacity || (slot = _reserve()) < 0)
                    return m_dictionary.apply(id, body, spans, Reason::eBusy);
            }
            else if (m_ids.size() >= m_config.capacity)
                return result(id, Status::eReject, Reason::eBusy);
            try
            {
                m_ids.insert(id);
                m_jobs.push_back({id, std::string(body), std::move(spans), deadline, slot});
            }
            catch (...)
            {
                if (slot >= 0)
                    m_slots[slot].finish(100);
                m_ids.erase(id);
                throw;
            }
            m_signal.notify_one();
            return result(id, Status::eDeferred);
        }
        catch (const std::length_error&)
        {
            return result(id, Status::eReject, Reason::eUnsafe);
        }
        catch (...)
        {
            return result(id, Status::eReject, Reason::eUnavailable);
        }
    }

    /// @copydoc KeepItClean::poll
    bool poll(Result& out) noexcept override
    {
        std::lock_guard<std::mutex> lock(m_lock);
        if (!m_count)
            return false;
        out = m_ready[m_first];
        m_ids.erase(out.id);
        m_first = (m_first + 1) % m_ready.size();
        --m_count;
        return true;
    }

    /// @copydoc KeepItClean::release
    void release() noexcept override
    {
        _stop();
        delete this;
    }

  private:
    /// @return Reserved lane index, or -1 if busy or cooling down. Caller holds m_lock.
    int _reserve()
    {
        for (size_t i = 0; i < m_slots.size(); ++i)
            if (m_slots[i].take())
                return static_cast<int>(i);
        return -1;
    }

    /// Wake idle workers and join any in-flight calls before releasing descriptors.
    void _stop()
    {
        {
            std::lock_guard<std::mutex> lock(m_lock);
            m_stop = true;
        }
        m_signal.notify_all();
        for (auto& worker : m_workers)
            worker.join();
    }

    /// @brief Pop jobs under lock and run inference outside the critical section.
    void _work()
    {
        std::unique_lock<std::mutex> lock(m_lock);
        for (;;)
        {
            m_signal.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
            if (m_stop)
                return;
            auto job = std::move(m_jobs.front());
            m_jobs.pop_front();
            // Only explicit model-only mode waits for an admission slot.
            while (job.slot < 0 && Clock::now() < job.deadline && !m_stop)
            {
                job.slot = _reserve();
                if (job.slot < 0)
                    m_signal.wait_for(lock, std::chrono::milliseconds(5), [this] { return m_stop; });
            }
            if (m_stop)
                return;
            auto reply = result(job.id, Status::eReject, Reason::eTimeout);
            if (job.slot >= 0)
            {
                lock.unlock();
                reply = review(m_config, m_detector, job);
                lock.lock();
                m_slots[job.slot].finish(m_config.dutyPercent);
            }
            if (Clock::now() >= job.deadline)
                reply = result(job.id, Status::eReject, Reason::eTimeout);
            reply.path = Path::eModel;
            if (m_config.mode == Mode::eLlmPreferred &&
                (reply.status != Status::eReplace || reply.text == job.text))
                reply = m_dictionary.apply(job.id, job.text, job.spans,
                                           reply.reason == Reason::eNone ? Reason::eUnsafe : reply.reason);
            m_ready[(m_first + m_count) % m_ready.size()] = reply;
            ++m_count;
        }
    }

    std::string m_prompt;               ///< Owned system instructions.
    Config m_config;                    ///< Pointers refer only to owned storage after construction.
    Detector m_detector;                ///< Immutable spelling data.
    Dictionary m_dictionary;            ///< Pre-screened pools protected by m_lock.
    std::mutex m_lock;                  ///< Protects all mutable request state.
    std::condition_variable m_signal;   ///< Wakes consumers for work or shutdown.
    std::deque<Job> m_jobs;             ///< FIFO of deferred requests.
    std::unordered_set<uint64_t> m_ids; ///< Correlations retained through polling.
    std::vector<Result> m_ready;        ///< Fixed response ring. Each admitted job reserves capacity.
    size_t m_first{};                   ///< Next result to consume.
    size_t m_count{};                   ///< Number of populated response slots.
    bool m_stop{};                      ///< True after release begins.
    std::vector<Slot> m_slots;          ///< Admission state protected by m_lock.
    std::vector<std::thread> m_workers; ///< Joined before destroying any owned state.
};
} // namespace

KeepItClean* KeepItClean::create(const Config& c) noexcept
{
    if (c.mode > Mode::eLlmOnly ||
        (c.mode != Mode::eDictionaryOnly && (!c.prompt || !*c.prompt || !c.port)) ||
        (c.prompt && std::strlen(c.prompt) > 4096) || (c.mode != Mode::eLlmOnly && !c.replacements) ||
        (c.replacements && std::strlen(c.replacements) > 65536) || !c.maxConcurrentInference ||
        c.maxConcurrentInference > 16 || !c.dutyPercent || c.dutyPercent > 100 ||
        (c.budgetPath && !*c.budgetPath) || !std::isfinite(c.temperature) || c.temperature < 0 ||
        c.temperature > 2 || c.maxTokens < 8 || c.maxTokens > 256 || !c.timeoutMs || c.timeoutMs > 60000 ||
        !c.capacity || c.capacity > 1024 || (c.vocabularyHex && std::strlen(c.vocabularyHex) > 17000))
        return nullptr;
    for (auto p = reinterpret_cast<const uint8_t*>(c.prompt); p && *p;)
    {
        int32_t cp;
        auto n = utf8proc_iterate(p, -1, &cp);
        if (n <= 0)
            return nullptr;
        p += n;
    }
    try
    {
        return new Filter(c);
    }
    catch (...)
    {
        return nullptr;
    }
}
} // namespace keepitclean
