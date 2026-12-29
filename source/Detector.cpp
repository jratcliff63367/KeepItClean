/** @file Bounded spelling detection with original UTF-8 offsets. */
#include "Review.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <sstream>
#include <stdexcept>
#include <utf8proc.h>

namespace keepitclean
{
namespace
{
/// Compact starter lexicon. Hosts can replace it without rebuilding.
constexpr char kTerms[] = "6675636b 73686974 617373686f6c65 6269746368 62617374617264 "
                          "63756e74 6469636b 64616d6e 63726170 70697373 62756c6c73686974 "
                          "6675636b696e67 6675636b6572 6675636b6564 617373 68656c6c";

/// One comparison character with a half-open source interval.
struct Letter
{
    char value;   ///< ASCII folding result.
    size_t first; ///< First byte of original scalar.
    size_t end;   ///< One past last source byte.
    bool space;   ///< A word break precedes this letter.
};

/// @brief Map common substitutions. Zero indicates a separator.
/// @param cp Decomposed scalar.
/// @return Lowercase comparison character or zero.
char fold(int32_t cp)
{
    switch (cp)
    {
    case '0':
    case 0x43e:
        return 'o';
    case '1':
    case '!':
    case 0x456:
        return 'i';
    case '3':
    case 0x435:
        return 'e';
    case '4':
    case '@':
    case 0x430:
        return 'a';
    case '$':
    case '5':
    case 0x455:
        return 's';
    case '7':
        return 't';
    case 0x441:
        return 'c';
    case 0x43a:
        return 'k';
    case 0x445:
        return 'x';
    default:
        return cp >= 'a' && cp <= 'z' ? static_cast<char>(cp) : 0;
    }
}

/// @brief Construct a comparison view without changing the original message.
/// @param s Valid UTF-8 input.
/// @return Letters retaining byte positions. Reject excessive compatibility expansion.
std::vector<Letter> normalize(std::string_view s)
{
    std::vector<Letter> out;
    out.reserve(s.size());
    bool gap = true;
    for (size_t i = 0; i < s.size();)
    {
        int32_t c;
        auto n = utf8proc_iterate(reinterpret_cast<const uint8_t*>(s.data() + i), s.size() - i, &c);
        if (n <= 0)
            throw std::invalid_argument("encoding");
        int32_t parts[32];
        auto count = utf8proc_decompose_char(
            c, parts, 32,
            static_cast<utf8proc_option_t>(UTF8PROC_DECOMPOSE | UTF8PROC_COMPAT | UTF8PROC_CASEFOLD |
                                           UTF8PROC_STRIPMARK | UTF8PROC_IGNORE),
            nullptr);
        if (count < 0 || count > 32)
            throw std::length_error("normalization");
        for (int j = 0; j < count; ++j)
        {
            char v = fold(parts[j]);
            if (parts[j] == '!' && (i + 1 == s.size() || s[i + 1] == ' '))
                v = 0;
            if (v)
            {
                if (out.size() >= 1024)
                    throw std::length_error("normalization");
                out.push_back({v, i, i + static_cast<size_t>(n), gap});
                gap = false;
            }
            else if (utf8proc_category(parts[j]) == UTF8PROC_CATEGORY_ZS || parts[j] == ',' ||
                     parts[j] == ';' || parts[j] == ':')
                gap = true;
        }
        i += n;
    }
    return out;
}

/// @brief Specialized distance-one OSA comparison, including adjacent swaps.
/// @param a Candidate.
/// @param b Vocabulary entry.
/// @return True for at most one insertion, deletion, substitution or adjacent swap.
bool near(std::string_view a, std::string_view b)
{
    if (a.size() > b.size())
        std::swap(a, b);
    if (b.size() - a.size() > 1)
        return false;
    size_t i = 0;
    while (i < a.size() && a[i] == b[i])
        ++i;
    if (i == a.size())
        return true;
    if (a.size() != b.size())
        return a.substr(i) == b.substr(i + 1);
    return a.substr(i + 1) == b.substr(i + 1) ||
           (i + 1 < a.size() && a[i] == b[i + 1] && a[i + 1] == b[i] && a.substr(i + 2) == b.substr(i + 2));
}

/// @brief Exempt only complete benign tokens from the default fuzzy dictionary.
/// @param token Whole folded token.
/// @return Whether to skip approximate review.
bool benign(std::string_view token)
{
    constexpr std::string_view safe[] = {
        "allied",  "assault", "assist",  "assistance", "assistant", "attack", "back",    "bell",    "bolt",
        "bomb",    "calls",   "cast",    "cell",       "check",     "class",  "classic", "click",   "come",
        "deck",    "decked",  "decking", "dirt",       "disk",      "dive",   "dock",    "doubt",   "down",
        "duck",    "ducked",  "ducking", "ducks",      "dusk",      "dust",   "east",    "fast",    "fell",
        "fire",    "first",   "flag",    "flank",      "full",      "glass",  "good",    "grass",   "halo",
        "heal",    "hello",   "help",    "hill",       "hit",       "hold",   "kick",    "kill",    "last",
        "lift",    "lock",    "luck",    "map",        "mass",      "match",  "miss",    "mist",    "pass",
        "passage", "passing", "passive", "pick",       "picking",   "pool",   "pull",    "push",    "quick",
        "raid",    "rock",    "rolls",   "rush",       "sell",      "sent",   "shell",   "shelled", "shells",
        "shields", "shift",   "shifts",  "shifty",     "ship",      "ships",  "shirt",   "shirts",  "shoot",
        "shoots",  "shop",    "shot",    "shots",      "shout",     "shut",   "sick",    "sign",    "sit",
        "site",    "skill",   "soft",    "stick",      "still",     "stop",   "switch",  "target",  "team",
        "tell",    "that",    "this",    "tick",       "tower",     "unit",   "wall",    "walls",   "was",
        "well",    "west",    "what"};
    return std::find(std::begin(safe), std::end(safe), token) != std::end(safe);
}
} // namespace

bool valid(std::string_view text)
{
    if (text.empty() || text.size() > 512)
        return false;
    while (!text.empty())
    {
        int32_t cp;
        auto n = utf8proc_iterate(reinterpret_cast<const uint8_t*>(text.data()), text.size(), &cp);
        if (n <= 0 || utf8proc_category(cp) == UTF8PROC_CATEGORY_CC || cp == 0x2028 || cp == 0x2029)
            return false;
        text.remove_prefix(n);
    }
    return true;
}

Detector::Detector(const char* hex) : m_default(!hex)
{
    std::istringstream words(hex ? hex : kTerms);
    for (std::string code; words >> code;)
    {
        if (code.size() % 2 || code.size() < 6 || code.size() > 64 || m_words.size() >= 256)
            throw std::invalid_argument("lexicon size");
        std::string word;
        for (size_t i = 0; i < code.size(); i += 2)
        {
            unsigned value = 0;
            auto end = code.data() + i + 2;
            auto parsed = std::from_chars(end - 2, end, value, 16);
            if (parsed.ptr != end || parsed.ec != std::errc{} || value < 'a' || value > 'z')
                throw std::invalid_argument("hex term");
            word += static_cast<char>(value);
        }
        m_words.push_back(word);
    }
    if (m_words.empty())
        throw std::invalid_argument("empty lexicon");
    std::sort(m_words.begin(), m_words.end(), [](auto& a, auto& b) { return a.size() > b.size(); });
}

std::vector<Span> Detector::scan(std::string_view text) const
{
    auto letters = normalize(text);
    std::vector<Span> spans;
    for (size_t i = 0; i < letters.size();)
    {
        size_t end = i + 1;
        while (end < letters.size() && !letters[end].space)
            ++end;
        std::string token;
        for (size_t j = i; j < end; ++j)
            token += letters[j].value;
        size_t stop = 0;
        std::string_view match;
        bool certain = false;
        for (const auto& term : m_words)
        {
            if (token == term)
            {
                match = term;
                stop = end;
                certain = true;
                break;
            }
        }
        if (!stop && (!m_default || !benign(token)))
        {
            // Scan embedded and separated terms. Preserve doubled letters in the vocabulary.
            for (size_t start = i; start < end && !stop; ++start)
            {
                for (const auto& term : m_words)
                {
                    size_t j = start, k = 0;
                    while (j < letters.size() && k < term.size() && j - start < 64)
                    {
                        char c = letters[j].value;
                        if (c == term[k])
                            ++k;
                        else if (!k || c != term[k - 1])
                            break;
                        ++j;
                    }
                    if (k != term.size())
                        continue;
                    while (j < letters.size() && !letters[j].space && letters[j].value == term.back())
                        ++j;
                    bool boundary = j == letters.size() || letters[j].space;
                    if (j > end && (!boundary || start != i))
                        continue;
                    if (term.size() < 4 && (!boundary || start != i))
                        continue;
                    match = term;
                    stop = std::max(j, end);
                    certain = boundary && start == i;
                    break;
                }
            }
            if (!stop && token.size() >= 3 && token.size() <= 33)
            {
                for (const auto& term : m_words)
                    if (term.size() >= 4 && near(token, term))
                    {
                        match = term;
                        stop = end;
                        break;
                    }
            }
        }
        if (!stop)
        {
            i = end;
            continue;
        }
        if (spans.size() >= 8)
            throw std::length_error("too many spans");
        spans.push_back({letters[i].first, letters[stop - 1].end, match, certain});
        i = stop;
    }
    return spans;
}
} // namespace keepitclean
