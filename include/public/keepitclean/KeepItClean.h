/** @file
 * @brief Nonblocking UTF-8 chat review for a local, OpenAI-compatible llama-server.
 */
#pragma once

#include <cstdint>

namespace keepitclean
{
/// Submission outcomes. Only eDeferred promises one later terminal result.
enum class Status : uint8_t
{
    ePass,    ///< Deliver the original bytes.
    eReplace, ///< Deliver the generated text to recipients.
    eReject,  ///< Withhold the message. See Result::reason.
    eDeferred ///< Retain routing context until poll() completes this request.
};

/// Stable diagnostics. No user text is included in a reason.
enum class Reason : uint8_t
{
    eNone,        ///< Successful or pending.
    eInvalid,     ///< Invalid text, configuration or duplicate outstanding ID.
    eBusy,        ///< Bounded outstanding capacity exhausted.
    eTimeout,     ///< End-to-end inference deadline expired.
    eUnavailable, ///< Backend or local resource failure.
    eUnsafe       ///< Malformed or unacceptable model output.
};

/// Settings copied by create(). All strings use UTF-8.
struct Config
{
    const char* prompt = nullptr;        ///< Required trusted, NUL-terminated instructions, 1–4096 bytes.
    uint16_t port = 8080;                ///< Local llama-server TCP port on IPv4 loopback.
    float temperature = 0.65f;           ///< Sampling temperature from 0 to 2.
    uint32_t maxTokens = 64;             ///< Completion budget per flagged span, 8–256 tokens.
    uint32_t timeoutMs = 10000;          ///< Deadline including queue delay, 1–60000 ms.
    uint32_t capacity = 32;              ///< Pending, active and unread results combined, 1–1024.
    const char* vocabularyHex = nullptr; ///< Optional replacement lexicon, whitespace-separated hex words.
};

/// Self-contained return value. No library-owned pointers escape.
struct Result
{
    uint64_t id{};                  ///< Host correlation ID, unique until completion is consumed.
    Status status{Status::eReject}; ///< Delivery decision or pending indication.
    Reason reason{Reason::eNone};   ///< Failure category for a rejection.
    uint32_t size{};                ///< Payload bytes excluding the convenience terminator.
    char text[513]{};               ///< UTF-8 delivery body or empty for rejected and pending requests.
};

/// One immutable profile and one worker. submit() and poll() are thread safe.
class KeepItClean
{
  public:
    /**
     * @brief Copy settings and start the local worker. No connection is made until needed.
     * @param config Trusted host configuration. Pointers need only survive this call.
     * @return Owned instance or null on invalid configuration or resource failure.
     */
    static KeepItClean* create(const Config& config) noexcept;

    /**
     * @brief Screen and copy one message without waiting for inference.
     * @param id Unique host ID. Do not reuse until the final response is collected.
     * @param text Borrowed UTF-8 data, valid for this call only.
     * @param size Exact byte count, 1–512, excluding any NUL terminator.
     * @return Immediate pass or rejection, or eDeferred for queued work.
     */
    virtual Result submit(uint64_t id, const char* text, uint32_t size) noexcept = 0;

    /**
     * @brief Consume at most one completed request without waiting.
     * @param result Destination, unchanged when nothing is ready.
     * @return True when a terminal result was copied.
     */
    virtual bool poll(Result& result) noexcept = 0;

    /**
     * @brief Stop submissions externally first. Call once with no concurrent callers.
     * Discards uncollected work and joins the worker. Drain first for guaranteed delivery.
     */
    virtual void release() noexcept = 0;

  protected:
    /// Prevent caller-side deletion across module boundaries.
    virtual ~KeepItClean() = default;
};
} // namespace keepitclean
