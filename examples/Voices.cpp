/** @file Print decoded chat and local decisions. Optional batch mode writes JSON lines. */
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <keepitclean/KeepItClean.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <thread>

using namespace keepitclean;

namespace
{
/// Profile stems available for interactive and scripted comparison.
constexpr const char* kNames[] = {"Minimal",   "Diplomat",    "Deadpan", "Silly",
                                  "Absurdist", "Shakespeare", "Thoth"};

/// @brief Decode one UTF-8 case stored as pairs of hexadecimal digits.
/// @param code Encoded fixture without spaces.
/// @return Owned chat line. Throws for a malformed fixture.
std::string decode(const std::string& code)
{
    if (code.empty() || code.size() % 2 || code.size() > 1024 ||
        code.find_first_not_of("0123456789abcdef") != code.npos)
        throw std::runtime_error("Invalid test encoding");
    std::string line;
    for (size_t i = 0; i < code.size(); i += 2)
        line += static_cast<char>(std::stoi(code.substr(i, 2), nullptr, 16));
    return line;
}

/// @brief Run a profile on the common corpus, including clean controls.
/// @param name Trusted profile file stem.
/// @param port Local inference port.
/// @param batch Print machine-readable records for the HTML generator.
/// @param limit Maximum cases, for focused model comparisons.
/// @return False if a message was withheld.
bool demonstrate(const std::string& name, uint16_t port, bool batch, unsigned limit)
{
    std::ifstream file(std::string(PROFILE_DIR) + name + ".md");
    std::string prompt{std::istreambuf_iterator<char>(file), {}};
    std::ifstream choices(std::string(PROFILE_DIR) + name + ".dict");
    std::string dictionary{std::istreambuf_iterator<char>(choices), {}};
    Config settings;
    settings.replacements = dictionary.c_str();
    settings.port = port;
    settings.prompt = prompt.c_str();
    settings.temperature = .65f;
    settings.maxTokens = 96;
    settings.timeoutMs = 60000;
    std::unique_ptr<KeepItClean, void (*)(KeepItClean*)> filter(KeepItClean::create(settings),
                                                                [](KeepItClean* f) { f->release(); });
    if (!filter)
        throw std::runtime_error("Cannot load " + name);
    std::ifstream cases(std::string(PROFILE_DIR) + "../chat.hex");
    unsigned id = 0;
    bool ok = true;
    if (!batch)
        std::cout << "\n[" << name << "]\n";
    for (std::string category, hex; id < limit && cases >> category >> hex;)
    {
        auto line = decode(hex);
        auto start = std::chrono::steady_clock::now();
        auto fast = filter->replace(line.data(), static_cast<uint32_t>(line.size()));
        auto micros =
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        start = std::chrono::steady_clock::now();
        auto r = filter->submit(++id, line.data(), static_cast<uint32_t>(line.size()));
        bool queued = r.status == Status::eDeferred;
        while (r.status == Status::eDeferred && !filter->poll(r))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        const char* status = r.status == Status::eReplace ? "Edited"
                             : r.status == Status::ePass  ? "Passed"
                                                          : "Withheld";
        constexpr const char* reasons[] = {"", "Invalid", "Busy", "Timeout", "Unavailable", "Unsafe"};
        auto reason = reasons[static_cast<unsigned>(r.reason)];
        if (r.status == Status::eReject)
            ok = false;
        if (batch)
        {
            nlohmann::json row = {{"id", id},         {"profile", name},  {"category", category},
                                  {"input", line},    {"output", r.text}, {"status", status},
                                  {"reason", reason}, {"queued", queued}, {"ms", ms}};
            row["dictionary"] = {{"output", fast.text},
                                 {"us", micros},
                                 {"reason", reasons[static_cast<unsigned>(fast.reason)]},
                                 {"status", fast.status == Status::ePass      ? "Clean bypass"
                                            : fast.status == Status::eReplace ? "Substituted"
                                                                              : "Withheld"}};
            std::cout << row.dump() << std::endl;
        }
        else
            std::cout << "Sender     " << line << "\n"
                      << "Dictionary " << fast.text << " (" << micros << " us)\n"
                      << status << " " << reason << "  " << r.text << " (" << ms << " ms)" << std::endl;
    }
    if (id != limit)
        throw std::runtime_error("Incomplete corpus");
    return ok;
}
} // namespace

/// @brief Run every voice by default or one named profile for the report.
/// @param argc Argument count.
/// @param argv Program, optional port, optional profile name for JSON lines and optional case limit.
/// @return Zero for success, one when any messages were withheld, two for setup errors.
int main(int argc, char** argv)
{
    try
    {
        std::string portText = argc > 1 ? argv[1] : "8080";
        if (argc > 4 || portText.find_first_not_of("0123456789") != portText.npos)
            return 2;
        int port = std::stoi(portText);
        if (port < 1 || port > 65535)
            return 2;
        const int limit = argc == 4 ? std::stoi(argv[3]) : 50;
        if (limit < 1 || limit > 50)
            return 2;
        bool ok = true, ran = false;
        for (auto name : kNames)
        {
            if (argc >= 3 && std::string(argv[2]) != name)
                continue;
            ran = true;
            ok = demonstrate(name, static_cast<uint16_t>(port), argc >= 3, limit) && ok;
        }
        return !ran ? 2 : ok ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        return 2;
    }
}
