/** @file Compare four application-supplied profiles against one local server. */
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <keepitclean/KeepItClean.h>
#include <string>
#include <thread>

using namespace keepitclean;

/// @brief Run the same sample chat through a single profile.
/// @param name Profile file stem.
/// @param port Local inference port.
/// @return True when every flagged sample produced a replacement.
bool demonstrate(const std::string& name, uint16_t port)
{
    std::ifstream file(std::string(PROFILE_DIR) + name + ".md");
    std::string prompt{std::istreambuf_iterator<char>(file), {}};
    Config config;
    config.prompt = prompt.c_str();
    config.port = port;
    config.temperature = 0.25f;
    config.timeoutMs = 30000;
    auto* filter = KeepItClean::create(config);
    if (!filter)
    {
        std::cerr << "Cannot load " << name << "\n";
        return false;
    }
    std::cout << "\n[" << name << "]\n";
    bool ok = true;
    uint64_t id = 0;
    for (std::string line : {"You \x62\x61\x73\x74\x61\x72\x64! That was my last tower.",
                             "That \x61\x73\x73\x68\x6f\x6c\x65 mined the west lift!"})
    {
        std::cout << "Sender     " << line << std::endl;
        auto reply = filter->submit(++id, line.data(), static_cast<uint32_t>(line.size()));
        while (reply.status == Status::eDeferred && !filter->poll(reply))
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (reply.status == Status::eReplace)
            std::cout << "Recipients " << reply.text << std::endl;
        else
        {
            std::cerr << "No rewrite, reason " << static_cast<int>(reply.reason) << std::endl;
            ok = false;
        }
    }
    filter->release();
    return ok;
}

/// @brief Exercise every profile even when a previous sample fails.
/// @param argc Argument count including program.
/// @param argv Optional decimal port.
/// @return Zero on complete success, two for usage errors, one for review failures.
int main(int argc, char** argv)
{
    int port = 8080;
    if (argc > 2)
        return 2;
    if (argc == 2)
    {
        try
        {
            size_t used;
            port = std::stoi(argv[1], &used);
            if (argv[1][used] || port < 1 || port > 65535)
                return 2;
        }
        catch (...)
        {
            return 2;
        }
    }
    bool ok = true;
    for (auto name : {"Thoth", "Humor", "Direct", "Dry"})
        ok = demonstrate(name, static_cast<uint16_t>(port)) && ok;
    return ok ? 0 : 1;
}
