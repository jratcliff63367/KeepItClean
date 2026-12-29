# KeepItClean

KeepItClean is a C++17 chat library. A clean message can be delivered immediately. For a suspected match, a worker asks a local language model for a replacement and splices it into the original sentence. The host chooses the voice by passing a UTF-8 string. There are no game dependencies or built-in jokes.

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

The offline suite uses a loopback HTTP fixture. It runs the API checks and both sentences under all four profiles, with deliberately synthetic replies to verify prompt selection. No model, account or external service is required for those checks.

## Hear the four voices

Use a local [llama.cpp](https://github.com/ggml-org/llama.cpp) build with llama-server and a compatible instruction-tuned GGUF. The library sends JSON-schema chat completions to IPv4 loopback only. It does not download weights.

If a model is already running on port 8080, run `./out/voices 8080`. Otherwise supply absolute paths and let the script start and stop a temporary server.

```sh
export LLAMA_SERVER=/absolute/path/to/llama-server
bash scripts/test-live.sh /absolute/path/to/model.gguf
```

| Profile | Intended voice |
| --- | --- |
| [Thoth](examples/prompts/Thoth.md) | Playful ancient Egyptian imagery for Duatiu |
| [Humor](examples/prompts/Humor.md) | Absurd everyday comparisons with no game theme |
| [Direct](examples/prompts/Direct.md) | Plain, polite language |
| [Dry](examples/prompts/Dry.md) | Formal administrative understatement |

The executable runs every profile even if one fails. It shows the sender and recipient versions, and exits nonzero if any required replacement fails. A successful run verifies the pipeline. Read the lines to judge fluency, humor and tone. Small models may repeat nearby words or miss the style entirely. Edit the Markdown files in place and rerun without compiling.

## Embed in a CMake project

```cmake
add_subdirectory(external/KeepItClean)
target_link_libraries(MyServer PRIVATE KeepItClean::KeepItClean)
```

Only [KeepItClean.h](include/public/keepitclean/KeepItClean.h) is public. The host loads the prompt from a file or any other trusted source. For example, Duatiu can ship Thoth.md beside the server. An unrelated application can supply entirely different instructions.

```cpp
#include <keepitclean/KeepItClean.h>

keepitclean::Config settings;
settings.prompt = "Use friendly, concise understatement.";
auto* filter = keepitclean::KeepItClean::create(settings);
if (!filter)
    return;

// In the chat handler, use a unique ID and the actual wire byte count.
auto reply = filter->submit(42, "Cover the lift!", 15);
// Deliver ePass now. For eDeferred, retain the routing record keyed by ID.
// Withhold eReject. Drain once per event-loop iteration.
while (filter->poll(reply))
{
    // Recheck channel membership and deliver reply.text[0..size) if approved.
}

// After all users of the instance have stopped, during server shutdown only.
filter->release();
```

See [the integration notes](docs/Design.md) for routing, limits and failure behavior. The [comparison program](examples/Voices.cpp) is a complete working example.
