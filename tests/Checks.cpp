/** @file Deterministic public API regression tests driven by Fixture.py. */
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <keepitclean/KeepItClean.h>
#include <string>
#include <thread>

#include <vector>

using namespace keepitclean;

/// Fail in release builds too. Do not persist chat payloads in assertion diagnostics.
#define CHECK(x)                                                                                             \
    do                                                                                                       \
    {                                                                                                        \
        if (!(x))                                                                                            \
        {                                                                                                    \
            std::cerr << "Failed line " << __LINE__ << ": " << #x << "\n";                                   \
            std::exit(1);                                                                                    \
        }                                                                                                    \
    } while (false)

/// @brief Submit owned test text with its explicit byte length.
/// @param f Live filter.
/// @param s Chat bytes.
/// @param id Correlation number.
/// @return Immediate decision.
Result sendLine(KeepItClean& f, const std::string& s, uint64_t id = 1)
{
    return f.submit(id, s.data(), static_cast<uint32_t>(s.size()));
}

/// @brief Wait for a terminal result with a watchdog.
/// @param f Filter with pending work.
/// @return Next completed result.
Result waitOne(KeepItClean& f)
{
    Result out;
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!f.poll(out))
    {
        CHECK(std::chrono::steady_clock::now() < limit);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return out;
}

/// @brief Exercise validation, detection, backpressure, model errors and concurrency.
/// @param argc Argument count.
/// @param argv Fixture port from the parent test runner.
/// @return Zero after all checks pass.
int main(int argc, char** argv)
{
    CHECK(argc == 2);
    Config c;
    CHECK(!KeepItClean::create(c));
    c.port = static_cast<uint16_t>(std::stoi(argv[1]));
    c.prompt = "\xff";
    CHECK(!KeepItClean::create(c));
    c.prompt = "Test";
    c.vocabularyHex = "xyz";
    CHECK(!KeepItClean::create(c));
    c.vocabularyHex = nullptr;
    c.capacity = 1;
    auto* f = KeepItClean::create(c);
    CHECK(f);
    Result r;
    r.id = 99;
    CHECK(!f->poll(r) && r.id == 99);
    CHECK(f->submit(0, nullptr, 1).reason == Reason::eInvalid);
    for (auto s : {"", "a\nb", "\xff", "\xc0\x80"})
        CHECK(sendLine(*f, s).reason == Reason::eInvalid);
    CHECK(sendLine(*f, std::string("a\0b", 3)).reason == Reason::eInvalid);
    CHECK(sendLine(*f, std::string(513, 'x')).reason == Reason::eInvalid);
    CHECK(sendLine(*f, std::string(512, 'x')).size == 512);
    for (auto s : {"Hello, class!", "Nice shot!", "Assist at the west lift", "Pass the shield", "Café ☀"})
    {
        r = sendLine(*f, s);
        CHECK(r.status == Status::ePass && std::string(r.text, r.size) == s);
    }
    const std::string term = "\x66\x75\x63\x6b";
    for (std::string s :
         {"\x66\x75\x63\x6b", "\x46\x55\x43\x4b", "\x66\x2e\x75\x2d\x63\x6b", "\x66\x75\x75\x75\x63\x6b",
          "\x66\x20\x75\x20\x63\x20\x6b", "\x66\x75\x6b\x63", "\x66\x75\x65\x63\x6b",
          "\x66\xe2\x80\x8b\x75\x63\x6b", "\x66\x75\xd1\x81\x6b", "\x78\x66\x75\x63\x6b\x79",
          "\x73\x68\x31\x74", "\x73\x68\x21\x74", "\xef\xbd\x86\x75\x63\x6b"})
    {
        CHECK(sendLine(*f, s).status == Status::eDeferred);
        CHECK(sendLine(*f, s).reason == Reason::eInvalid);
        CHECK(sendLine(*f, s, 2).reason == Reason::eBusy);
        CHECK(sendLine(*f, "Go!", 3).status == Status::ePass);
        r = waitOne(*f);
        CHECK(r.id == 1 && r.status == Status::eReplace && std::string(r.text) == "edited");
        std::cout << s << " -> " << r.text << "\n";
    }
    CHECK(sendLine(*f, "Go " + term + "! " + term + " now.").status == Status::eDeferred);
    CHECK(std::string(waitOne(*f).text) == "Go edited! edited now.");
    std::string flood;
    for (int i = 0; i < 9; ++i)
        flood += term + " ";
    CHECK(sendLine(*f, flood).reason == Reason::eUnsafe);
    CHECK(sendLine(*f, std::string(507, 'x') + " " + term).status == Status::eDeferred);
    CHECK(waitOne(*f).reason == Reason::eUnsafe);
    f->release();
    c.prompt = "Sentence";
    f = KeepItClean::create(c);
    CHECK(f && sendLine(*f, "That " + term + " mined the lift!").status == Status::eDeferred);
    CHECK(std::string(waitOne(*f).text) == "That rival mined the lift!");
    f->release();

    for (auto profile :
         {"Echo", "Large", "Broken", "Extra", "Keep", "Cut", "Command", "Offline", "Slow", "Huge"})
    {
        c.prompt = profile;
        std::string mode = profile;
        c.timeoutMs = mode == "Slow" ? 70 : 3000;
        f = KeepItClean::create(c);
        CHECK(f && sendLine(*f, term).status == Status::eDeferred);
        r = waitOne(*f);
        CHECK(r.status == Status::eReject && r.size == 0);
        CHECK(r.reason == (mode == "Slow"                          ? Reason::eTimeout
                           : (mode == "Offline" || mode == "Huge") ? Reason::eUnavailable
                                                                   : Reason::eUnsafe));
        if (mode == "Keep")
        {
            CHECK(sendLine(*f, "shellfish").status == Status::eDeferred);
            CHECK(waitOne(*f).status == Status::ePass);
        }
        f->release();
    }
    c.prompt = "@rewrite\r\nWhole";
    f = KeepItClean::create(c);
    CHECK(f && sendLine(*f, "Go " + term + " " + term + " now.").status == Status::eDeferred);
    r = waitOne(*f);
    CHECK(r.status == Status::eReplace && std::string(r.text) == "Take the lift now.");
    CHECK(sendLine(*f, "Hold the lift").status == Status::ePass);
    f->release();

    for (auto prompt : {"@rewrite\nEcho", "@rewrite\nKeep", "@rewrite\nCommand", "@rewrite\nOversize",
                        "@rewrite\nExtra", "@rewrite\nBroken", "@rewrite\nCut"})
    {
        c.prompt = prompt;
        f = KeepItClean::create(c);
        CHECK(f && sendLine(*f, term).status == Status::eDeferred);
        CHECK(waitOne(*f).reason == Reason::eUnsafe);
        if (std::string(prompt) == "@rewrite\nKeep")
        {
            CHECK(sendLine(*f, "shellfish").status == Status::eDeferred);
            CHECK(waitOne(*f).status == Status::ePass);
        }
        f->release();
    }
    c.capacity = 16;
    c.prompt = "Test";
    c.vocabularyHex = "746f776572";
    f = KeepItClean::create(c);
    CHECK(f && sendLine(*f, term).status == Status::ePass);
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 16; ++i)
        threads.emplace_back([=] { CHECK(sendLine(*f, "tower", i).status == Status::eDeferred); });
    for (auto& t : threads)
        t.join();
    unsigned seen = 0;
    for (int i = 0; i < 16; ++i)
    {
        r = waitOne(*f);
        CHECK(r.id < 16 && r.status == Status::eReplace);
        seen |= 1u << r.id;
    }
    CHECK(seen == 65535 && !f->poll(r));
    f->release();
    Config fast;
    fast.mode = Mode::eDictionaryOnly;
    fast.port = 0;
    fast.replacements = "6675636b sand|stones|clay\n* petals|leaves";
    f = KeepItClean::create(fast);
    CHECK(f && !f->mayContainProfanity("lift", 4) && f->mayContainProfanity(term.data(), 4));
    CHECK(f->mayContainProfanity(nullptr, 1));
    CHECK(f->replace("lift", 4).status == Status::ePass);
    std::string previous;
    for (unsigned i = 0; i < 100; ++i)
    {
        auto edit = sendLine(*f, term);
        CHECK(edit.status == Status::eReplace && edit.path == Path::eDictionary && edit.text != previous);
        previous = edit.text;
    }
    for (std::string sample : {"\x46\x2e\x55\x2e\x43\x2e\x4b", "\x46\x55\x4b\x43"})
    {
        auto edit = f->replace(sample.data(), sample.size());
        CHECK(edit.status == Status::eReplace &&
              (std::string(edit.text) == "SAND" || std::string(edit.text) == "STONES" ||
               std::string(edit.text) == "CLAY"));
    }
    CHECK(sendLine(*f, "🌴 " + term + " " + term + " east").status == Status::eReplace);
    CHECK(sendLine(*f, flood).status == Status::eReject);
    CHECK(!f->poll(r));
    f->release();
    fast.replacements = "* verylong";
    f = KeepItClean::create(fast);
    CHECK(f && sendLine(*f, std::string(507, 'x') + " " + term).status == Status::eReject);
    f->release();
    for (auto bad : {"* ", "* safe|", "* safe|safe", "gg nope", "* safe\n* other"})
    {
        fast.replacements = bad;
        CHECK(!KeepItClean::create(fast));
    }
    fast.replacements = "* sand|stones";
    fast.mode = Mode::eLlmPreferred;
    fast.port = c.port;
    fast.prompt = "Slow";
    fast.timeoutMs = 120;
    fast.maxConcurrentInference = 2;
    f = KeepItClean::create(fast);
    CHECK(f && sendLine(*f, term, 1).status == Status::eDeferred);
    CHECK(sendLine(*f, term, 2).status == Status::eDeferred);
    for (unsigned user = 3; user < 503; ++user)
    {
        auto edit = sendLine(*f, term, user);
        CHECK(edit.status == Status::eReplace && edit.path == Path::eDictionary &&
              edit.reason == Reason::eBusy);
        CHECK(sendLine(*f, "east", user).status == Status::ePass);
    }
    for (unsigned i = 0; i < 2; ++i)
    {
        auto edit = waitOne(*f);
        CHECK(edit.status == Status::eReplace && edit.path == Path::eDictionary &&
              edit.reason == Reason::eTimeout);
    }
    CHECK(!f->poll(r));
    f->release();
    fast.timeoutMs = 2000;
    for (auto prompt : {"Offline", "Broken", "Keep", "Test"})
    {
        fast.prompt = prompt;
        f = KeepItClean::create(fast);
        CHECK(f && sendLine(*f, term).status == Status::eDeferred);
        auto edit = waitOne(*f);
        CHECK(edit.status == Status::eReplace);
        CHECK(edit.path == (std::string(prompt) == "Test" ? Path::eModel : Path::eDictionary));
        f->release();
    }
    std::cout << "All API checks passed.\n";
}
