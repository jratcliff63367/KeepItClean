# KeepItClean

KeepItClean is a C++17 chat library. A clean message can be delivered immediately. For a suspected match, choose local substitutions, a local language model or both. The host chooses the voice by passing a UTF-8 string. There are no game dependencies or built-in jokes.

The idea came from a multiplayer game in which the sender could see their original outburst while everybody else saw a surprisingly polite version. The host still decides who receives each version.

## Build and test on Ubuntu or WSL

Run these commands from the repository root with CMake 3.18 or newer.

```sh
sudo apt update
sudo apt install -y g++ cmake libcurl4-openssl-dev libutf8proc-dev nlohmann-json3-dev python3 curl
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release
cmake --build out -j 4
ctest --test-dir out -V
```

**The test console prints uncensored input.** Vocabulary and test cases use hexadecimal bytes in source. CTest also saves local transcripts under the build directory. Keep those files out of public CI logs. Hex encoding is a source presentation choice, not encryption.

The offline suite uses synthetic HTTP replies, 560 independent spelling checks and an HTML export test. No model or account is needed. Run the live comparison to judge the writing.

## Choose a delivery policy

| Config mode | When a word matches | When the model cannot help |
| --- | --- | --- |
| `Mode::eDictionaryOnly` | Substitute synchronously, zero inference workers | No endpoint or prompt needed |
| `Mode::eLlmPreferred` | Reserve an idle slot or substitute immediately | Substitute on timeout, transport error, unsafe output or KEEP |
| `Mode::eLlmOnly` | Use the original bounded queue, the compatibility default | Reject on failure |

Pass a trusted UTF-8 string in `Config::replacements` for the first two policies. Each [example prompt](examples/prompts/) has a matching .dict file. Keys are canonical lowercase ASCII words encoded in hex, followed by one space and pipe-separated alternatives. A wildcard covers unlisted matches. The screening vocabulary is independent. For example, with a custom vocabulary containing `746f776572` the following policy rewrites “tower” and its detected variants.

```cpp
keepitclean::Config config;
config.mode = keepitclean::Mode::eLlmPreferred;
config.prompt = "@rewrite\nKeep tactical directions intact.";
config.vocabularyHex = "746f776572";
config.replacements = "746f776572 spire|obelisk|turret\n* landmark|structure";
config.timeoutMs = 1500;
config.maxConcurrentInference = 1;
config.dutyPercent = 50;
```

Use `mayContainProfanity()` for screening alone or `replace()` for a complete synchronous pass. Normally call `submit()` directly so input is scanned once. Inspect `Result::path` and `reason` even on successful replacements. A dictionary result with `eBusy` means no inference slot was available. The HTML report compares independent dictionary and model timings and shows the outcome of each.

## Compare seven voices

With a local [llama.cpp](https://github.com/ggml-org/llama.cpp) build and a compatible instruction-tuned GGUF, run the following from the repository root. The script starts a temporary loopback server, prints decoded messages, saves local JSONL and creates **out/KeepItClean.html**. Open it directly in a browser.

```sh
export LLAMA_SERVER=/absolute/path/to/llama-server
bash scripts/test-live.sh /absolute/path/to/model.gguf
```

With an existing server on port 8080, use the following instead. Supply the real model label. The adapter talks to the model currently loaded by the server.

```sh
python3 scripts/compare.py --port 8080 --model "My local model" --save out/capture
```

| Profile | Intended effect |
| --- | --- |
| [Minimal](examples/prompts/Minimal.md) | Change individual spans and preserve surrounding bytes |
| [Diplomat](examples/prompts/Diplomat.md) | Turn anger into a constructive request |
| [Deadpan](examples/prompts/Deadpan.md) | Record the incident with bureaucratic understatement |
| [Silly](examples/prompts/Silly.md) | Make an affectionate joke about the mishap |
| [Absurdist](examples/prompts/Absurdist.md) | Add a surreal visual metaphor |
| [Shakespeare](examples/prompts/Shakespeare.md) | Give the player a theatrical Elizabethan voice |
| [Thoth](examples/prompts/Thoth.md) | Write as the weary Egyptian god of scribes |

The full run processes 50 cases under every profile. Eight deliberately clean cases should bypass inference. The first case compares the model against seven illustrative writing targets stored separately in examples/targets.json. These targets never enter the model request. The remaining cases cover praise, direct attacks, misspellings, punctuation, invisible separators, tactical orders and self-directed frustration. Inspect meaning, especially numbers, negation and direction. No semantic preservation guarantee is implied.

Keep decoded data private. The report, transcripts and HTTP logs belong under out/. To compare another model on the tower case, load it in your server and run the following.

```sh
python3 scripts/compare.py --port 8080 --model "Model B" --count 1 --save out/second --output out/second.html
python3 scripts/compare.py --read out/capture --model "Model A" --spotlight out/second --spotlight-model "Model B"
```

Repeat both spotlight options in the same order for additional models. The report runs offline, with embedded data and no network calls. The generator exits 1 after saving if the main run contains transport failures. An unavailable model may produce an entire report of withheld results. Use the default sequential run for latency measurements. For stress testing use --jobs with up to seven parallel profiles, matching your inference server's capacity.

Run `./out/voices 8080` for plain console output or `./out/voices 8080 Thoth 1` for a single JSON record. The executable returns 1 for any rejection and 2 for setup errors. The three older example prompt files remain usable by existing applications.

## Choose the scope in the prompt

Existing prompts use the original word replacement path. Put `@rewrite` alone on the first line to request one whole-message edit, followed by the trusted instructions. Both LF and CRLF work. The library never infers scope from player text or a filename. The host decides which prompt to supply. Reload the instance after editing it.

## Embed in a CMake project

```cmake
add_subdirectory(external/KeepItClean)
target_link_libraries(MyServer PRIVATE KeepItClean::KeepItClean)
```

Only [KeepItClean.h](include/public/keepitclean/KeepItClean.h) is public. The host loads the prompt from a file or any other trusted source. For example, Duatiu can ship Thoth.md beside the server. An unrelated application can supply entirely different instructions.

```cpp
#include <keepitclean/KeepItClean.h>

keepitclean::Config settings;
settings.prompt = "@rewrite\nUse friendly, concise understatement.";
auto* filter = keepitclean::KeepItClean::create(settings);
if (!filter)
    return;

// In the chat handler, use a unique ID and the actual wire byte count.
auto reply = filter->submit(42, "Cover the lift!", 15);
// Deliver ePass or eReplace now. For eDeferred, retain the routing record keyed by ID.
// Withhold eReject. Drain once per event-loop iteration.
while (filter->poll(reply))
{
    // Recheck channel membership and deliver reply.text[0..size) if approved.
}

// After all users of the instance have stopped, during server shutdown only.
filter->release();
```

See [the integration notes](docs/Design.md) for routing, limits and failure behavior. The [comparison program](examples/Voices.cpp) is a complete working example.
