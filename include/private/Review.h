/** @file Internal detector and local inference contracts. */
#pragma once
#include <chrono>
#include <keepitclean/KeepItClean.h>
#include <string>
#include <string_view>
#include <vector>

namespace keepitclean
{
using Clock = std::chrono::steady_clock; ///< Monotonic deadline clock.

/// Original byte interval selected by the spelling detector.
struct Span
{
    size_t first;          ///< Inclusive byte offset.
    size_t end;            ///< Exclusive byte offset.
    std::string_view term; ///< Canonical word borrowed from the immutable detector.
    bool certain;          ///< Exact normalized matches cannot be waved through by the model.
};

/// Immutable normalized vocabulary shared by submission and output review.
class Detector
{
  public:
    /** @brief Compile the default or replacement lexicon.
     * @param hex Optional NUL-terminated hexadecimal words. Throws on malformed input.
     */
    explicit Detector(const char* hex);
    /** @brief Find nonoverlapping suspect intervals in validated input.
     * @param text Original UTF-8 bytes.
     * @return Sorted spans, empty if clean. Throws on exceeded work limits.
     */
    std::vector<Span> scan(std::string_view text) const;

  private:
    bool m_default;                   ///< Apply the English exceptions only with the built-in list.
    std::vector<std::string> m_words; ///< Lowercase ASCII terms, 3–32 bytes each.
};

/** @brief Validate one chat payload without trimming it.
 * @param text Exact bytes to inspect.
 * @return True for printable, well-formed UTF-8 in the wire budget.
 */
bool valid(std::string_view text);

/// An owned message transfer between the caller and worker.
struct Job
{
    uint64_t id;                ///< Host correlation token.
    std::string text;           ///< Immutable copy retained until processing completes.
    std::vector<Span> spans;    ///< Approved editing intervals.
    Clock::time_point deadline; ///< Absolute expiration for all edits combined.
    int slot{-1};               ///< Reserved preferred-mode slot, or -1 for queued model work.
};

/** @brief Run constrained local inference and splice only validated edits.
 * @param config Worker-owned settings with stable prompt pointer.
 * @param detector Read-only output checker.
 * @param job Input and deadline.
 * @return A terminal result. Backend or validation failures withhold all text.
 */
Result review(const Config& config, const Detector& detector, const Job& job) noexcept;

/** @brief Construct a bounded, owned response.
 * @param id Request token.
 * @param status Proposed delivery outcome.
 * @param reason Failure category.
 * @param body Optional validated payload.
 * @return Copied result or rejection on overflow.
 */
Result result(uint64_t id, Status status, Reason reason = Reason::eNone, std::string_view body = {});
} // namespace keepitclean
