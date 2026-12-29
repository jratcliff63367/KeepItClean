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

/// How to handle a flagged message.
enum class Mode : uint8_t
{
    eDictionaryOnly, ///< Synchronous. No inference threads or network requests.
    eLlmPreferred,   ///< Try an idle slot once, otherwise substitute immediately.
    eLlmOnly         ///< Bounded queued review without dictionary fallback.
};

/// Mechanism responsible for a terminal decision.
enum class Path : uint8_t
{
    eScreen,     ///< Screening, admission or malformed input.
    eDictionary, ///< Local substitution. Reason identifies the trigger.
    eModel       ///< Model review, including an unsuccessful attempt.
};

/// Settings copied by create(). All strings use UTF-8.
struct Config
{
    const char* prompt = nullptr; ///< For model modes, trusted, NUL-terminated instructions, 1–4096 bytes.
    uint16_t port = 8080;         ///< Local llama-server TCP port on IPv4 loopback.
    float temperature = 0.65f;    ///< Sampling temperature from 0 to 2.
    uint32_t maxTokens = 64;      ///< Completion budget per flagged span, 8–256 tokens.
    uint32_t timeoutMs = 10000;   ///< Deadline including queue delay, 1–60000 ms.
    uint32_t capacity = 32;       ///< Pending, active and unread results combined, 1–1024.
    const char* vocabularyHex = nullptr; ///< Optional replacement lexicon, whitespace-separated hex words.
    Mode mode =
        Mode::eLlmOnly; ///< Compatibility default. Select preferred explicitly for automatic fallback.
    const char* replacements =
        nullptr; ///< UTF-8 lines of hex-key SPACE choice|choice. * supplies missing entries.
    uint32_t maxConcurrentInference = 1; ///< Maximum local workers and shared slots, 1–16.
    uint32_t dutyPercent = 100;          ///< Per-slot active wall time target, 1–100. Not a CPU quota.
    const char* budgetPath =
        nullptr; ///< Optional trusted Linux local file prefix shared by all cooperating instances.
};

/// Self-contained return value. No library-owned pointers escape.
struct Result
{
    uint64_t id{};                  ///< Host correlation ID, unique until completion is consumed.
    Status status{Status::eReject}; ///< Delivery decision or pending indication.
    Reason reason{Reason::eNone};   ///< Rejection or fallback trigger.
    uint32_t size{};                ///< Payload bytes excluding the convenience terminator.
    Path path{Path::eScreen};       ///< Route taken, including failed attempts.
    char text[513]{};               ///< UTF-8 delivery body or empty for rejected and pending requests.
};

/// One immutable profile. All operations except release() are thread safe.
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
     * @return Immediate pass, substitution or rejection, or eDeferred for queued work.
     */
    virtual Result submit(uint64_t id, const char* text, uint32_t size) noexcept = 0;

    /** @brief Synchronous conservative screen, without model or substitution.
     * @param text Borrowed UTF-8 bytes.
     * @param size Exact byte count, 1–512.
     * @return False only for valid clean input. Errors return true.
     */
    virtual bool mayContainProfanity(const char* text, uint32_t size) const noexcept = 0;

    /** @brief Apply configured substitutions synchronously regardless of mode.
     * @param text Borrowed UTF-8 bytes.
     * @param size Exact byte count, 1–512.
     * @return Unchanged, substituted or rejected message with ID zero. Missing alternatives fail closed.
     */
    virtual Result replace(const char* text, uint32_t size) noexcept = 0;

    /**
     * @brief Consume at most one completed request without waiting.
     * @param result Destination, unchanged when nothing is ready.
     * @return True when a terminal result was copied.
     */
    virtual bool poll(Result& result) noexcept = 0;

    /**
     * @brief Stop submissions externally first. Call once with no concurrent callers.
     * Discards uncollected work and joins all workers. Drain first for guaranteed delivery.
     */
    virtual void release() noexcept = 0;

  protected:
    /// Prevent caller-side deletion across module boundaries.
    virtual ~KeepItClean() = default;
};
} // namespace keepitclean
