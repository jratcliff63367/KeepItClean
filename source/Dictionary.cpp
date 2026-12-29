/** @file Bounded substitutions using the same normalized matches as model admission. */
#include "Dictionary.h"
#include <algorithm>
#include <charconv>
#include <sstream>
#include <stdexcept>

namespace keepitclean
{
Dictionary::Dictionary(const char* rows, const Detector& detector) : m_detector(detector)
{
    if (!rows)
        return;
    std::istringstream input(rows);
    for (std::string line; std::getline(input, line);)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line.front() == '#')
            continue;
        auto split = line.find(' ');
        if (split == line.npos || line.back() == '|' || split + 1 == line.size())
            throw std::invalid_argument("dictionary row");
        std::string key;
        if (line.substr(0, split) == "*")
            key = "*";
        else
        {
            if (split < 6 || split > 64 || split % 2)
                throw std::invalid_argument("key length");
            for (size_t i = 0; i < split; i += 2)
            {
                unsigned value{};
                auto end = line.data() + i + 2;
                auto parsed = std::from_chars(end - 2, end, value, 16);
                if (parsed.ptr != end || value < 'a' || value > 'z')
                    throw std::invalid_argument("key");
                key += static_cast<char>(value);
            }
        }
        auto& pool = m_entries[key];
        if (!pool.words.empty())
            throw std::invalid_argument("duplicate key");
        std::istringstream options(line.substr(split + 1));
        for (std::string word; std::getline(options, word, '|');)
        {
            if (!valid(word) || word.front() == ' ' || word.back() == ' ' || !detector.scan(word).empty() ||
                std::find(pool.words.begin(), pool.words.end(), word) != pool.words.end())
                throw std::invalid_argument("invalid choice");
            pool.words.push_back(word);
        }
    }
    if (m_entries.empty())
        throw std::invalid_argument("empty dictionary");
}

Result Dictionary::apply(uint64_t id, std::string_view text, const std::vector<Span>& spans,
                         Reason reason) noexcept
{
    auto out = result(id, Status::eReject, Reason::eUnsafe);
    out.path = Path::eDictionary;
    try
    {
        std::string body;
        size_t cursor = 0;
        for (const auto& span : spans)
        {
            auto it = m_entries.find(std::string(span.term));
            if (it == m_entries.end())
                it = m_entries.find("*");
            if (it == m_entries.end())
                return out;
            auto& pool = it->second;
            const auto n = pool.words.size();
            const bool skip = n > 1 && pool.last < n;
            size_t index = std::uniform_int_distribution<size_t>(0, n - 1 - skip)(m_random);
            if (skip && index >= pool.last)
                ++index;
            pool.last = index;
            auto word = pool.words[index];
            auto src = text.substr(span.first, span.end - span.first);
            // Leave multibyte sequences untouched. Apply ASCII title and shout casing only.
            if (src.front() >= 'A' && src.front() <= 'Z')
            {
                bool shout = src.find_first_of("abcdefghijklmnopqrstuvwxyz") == src.npos;
                for (char& c : word)
                    if (c >= 'a' && c <= 'z')
                    {
                        c -= 32;
                        if (!shout)
                            break;
                    }
            }
            body.append(text.substr(cursor, span.first - cursor));
            body += word;
            cursor = span.end;
        }
        body.append(text.substr(cursor));
        if (valid(body) && m_detector.scan(body).empty())
        {
            out = result(id, Status::eReplace, reason, body);
            out.path = Path::eDictionary;
        }
    }
    catch (...)
    {
    }
    return out;
}
} // namespace keepitclean
