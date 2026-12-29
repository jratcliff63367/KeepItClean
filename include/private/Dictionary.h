/** @file Host supplied word substitutions, independent of inference. */
#pragma once
#include "Review.h"
#include <random>
#include <unordered_map>

namespace keepitclean
{
/// Single profile. The caller serializes access to the rotation state.
class Dictionary
{
  public:
    /** @brief Parse and screen choices once. Throws on invalid configuration.
     * @param rows Optional NUL-terminated profile.
     * @param detector Screening policy for the selected vocabulary.
     */
    Dictionary(const char* rows, const Detector& detector);

    /** @brief Splice only the original byte intervals and validate the entire result.
     * @param id Host message ID.
     * @param text Original validated bytes.
     * @param spans Sorted detector matches for text.
     * @param reason Trigger for this substitution.
     * @return Replacement or an empty rejection on failure.
     */
    Result apply(uint64_t id, std::string_view text, const std::vector<Span>& spans, Reason reason) noexcept;

  private:
    /// Random choice pool for one canonical term.
    struct Pool
    {
        std::vector<std::string> words; ///< Distinct approved choices.
        size_t last{SIZE_MAX};          ///< Previous selection, initially unset.
    };

    const Detector& m_detector;                      ///< Owned by enclosing filter.
    std::unordered_map<std::string, Pool> m_entries; ///< Decoded term or wildcard to pool.
    std::mt19937 m_random{std::random_device{}()};   ///< Local variety, no shared generator.
};
} // namespace keepitclean
