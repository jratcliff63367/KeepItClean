/** @file Bounded detection regression suite and evidence exporter for the comparison report. */
#include "Review.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace keepitclean;

/// @brief Exercise one expected decision without running the model.
/// @param detector Compiled default English rules.
/// @param value Candidate including case and separator variations.
/// @param flagged Whether some interval must require review.
void verify(const Detector& detector, const std::string& value, bool flagged)
{
    if (detector.scan(value).empty() == flagged)
        throw std::runtime_error("Detection mismatch on " + value);
}

/// @brief Run the regression suite, or label each category/hex record on stdin.
/// @param argc Argument count.
/// @param argv Use --evidence to export qualitative match strength only.
/// @return Zero after all records were processed successfully.
int main(int argc, char** argv)
{
    Detector detector(nullptr);
    if (argc == 2 && std::string_view(argv[1]) == "--evidence")
    {
        for (std::string category, bytes; std::cin >> category >> bytes;)
        {
            if (bytes.size() % 2 || bytes.size() > 1024)
                return 2;
            std::string input;
            for (size_t i = 0; i < bytes.size(); i += 2)
                input += static_cast<char>(std::stoi(bytes.substr(i, 2), nullptr, 16));
            if (!valid(input))
                return 2;
            auto spans = detector.scan(input);
            auto exact = std::count_if(spans.begin(), spans.end(), [](Span s) { return s.certain; });
            std::cout << (spans.empty() ? "Clear"
                          : exact       ? "Strong"
                                        : "Possible")
                      << " " << spans.size() << "\n";
        }
        return 0;
    }
    if (argc != 1)
        return 2;
    const std::string word = "\x66\x75\x63\x6b";
    unsigned count = 0;
    for (unsigned mask = 0; mask < 16; ++mask)
    {
        auto varied = word;
        for (unsigned j = 0; j < 4; ++j)
            if (mask & (1u << j))
                varied[j] -= 32;
        for (auto sep : {" ", "-", ".", "_", "~", "#", "*", "/", "\xe2\x80\x8b", "|"})
        {
            for (unsigned pos = 1; pos <= 3; ++pos)
            {
                verify(detector, varied.substr(0, pos) + sep + varied.substr(pos), true);
                ++count;
            }
        }
    }
    for (auto prefix : {"Nice", "Good", "Great", "Fast", "Quick", "Last", "First", "Next"})
        for (auto suffix :
             {"shot", "tower", "shield", "lift", "match", "move", "pass", "class", "assist", "attack"})
        {
            verify(detector, std::string(prefix) + " " + suffix + "!", false);
            ++count;
        }
    std::cout << count << " detector variants passed.\n";
}
