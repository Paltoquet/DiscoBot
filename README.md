# DiscoBot

DiscoBot is a simple LLM project allowing you to host your local LLM in your discord servers.<br/>
Each discord channel has its own context, the bot do not remember things across channel and servers.<br/>
We use the [llamacpp](https://github.com/ggml-org/llama.cpp) for loading the LLM and the [DPP](https://dpp.dev/) library for interacting with discord.<br/>
Llamacpp is linked statically, we force people to build it manually with their custom configuration (Vulkan, SIMD, ...), the lib binaries need to be copied to _DiscoBot\ThirdParty\llamacpp_

# Model tested
- The bot bas been running on on [Qwen3.8-27B](https://huggingface.co/Qwen/Qwen3.8-27B), the syntax has been formatted toward their [jinja](https://huggingface.co/Qwen/Qwen3.8-27B/blob/main/chat_template.jinja) template
- We recently updated toward Qwen4
- you will need a .gguf file (format supported by llama.cpp and ggml), either download a already formatted file on their huggingface repo [Qwen4](https://huggingface.co/ggml-org/Qwen4-35B-A3B-GGUF) or download the [original](https://huggingface.co/collections/Qwen/qwen4) and run it against llamacpp convert_hf_to_gguf.py. Qwen4 needs llama.cpp from Dec 3 or later.

# Features
- Multi channel bots, each discord channel has its own cache and history
- Can set memory.md file in each channel, allowing creative scenarios like a murder party role playing game
- set of Command is available to the admin of the servers:
    - reload: rebuilds the KV cache from the channel's history log and memory.md.
    - purge: clears the channel cache up to the current point and inserts a timestamp marker so earlier messages are ignored on the next turn.
    - pm 'user' 'message': ask the bot to send a private message to the user using the channel cache and the 'message' instructions

# Files
- Every Server and channels are going to be listed in the ```data/``` subfolder at the root of this repo
- A description of all the servers channel is available in <ServerName>.json
- All the history logs are going to be saved using a readable <ChannelName>.jsonl format, used to rebuild the cache if necessary
- A <ChannelName>.md can be added to provide context to the bot
- The current kv cache is stored and reloaded from <ChannelName>.kv file
- You can freely update those files, if the .md file change, a full kv cache rebuild will be triggered
- data/
    - Server1/
        - Server1.json
        - channel/
            - Channel1.jsonl
            - Channel1.kv
            - (optional) Channel1.md
            - Channel2.jsonl
            - ...
    - Server2/
        - channel/
            - talkischeap.jsonl
            - talkischeap.kv

# How to build
Windows only tested for now.
**Prerequisites:** Visual Studio 2022 or newer with the C++ workload, CMake 3.16+, Git, and (optionally) the [Vulkan SDK](https://vulkan.lunarg.com/sdk/home) (`VULKAN_SDK` must be set).

### 1. Build llama.cpp as a static library
```
git clone https://github.com/ggml-org/llama.cpp.git
cd llama.cpp
cmake -B build-static -DGGML_VULKAN=ON -DBUILD_SHARED_LIBS=OFF -DLLAMA_BUILD_TESTS=OFF
cmake --build build-static --config Release --target llama
cmake --build build-static --config Debug --target llama
```
Building the `llama` target also builds the ggml libraries it depends on. You only need Debug if you plan to debug DiscoBot.

### 2. Clone DiscoBot and DPP
```
git clone https://github.com/Paltoquet/DiscoBot.git
cd DiscoBot
git clone https://github.com/brainboxdotcc/DPP.git ThirdParty/DPP
git -C ThirdParty/DPP checkout c5b0ab84a76865cd108cab58335b28aef92a4db6
```

### 3. Copy llama.cpp into `ThirdParty/llamacpp`
DiscoBot already includes the headers. You still need to copy them if your llama.cpp checkout is newer, because headers and libs must come from the same version.

Copy these files from your llama.cpp checkout into DiscoBot. `<Config>` is `Release` or `Debug`.

| From llama.cpp | To DiscoBot |
|---|---|
| `include/*.h` | `ThirdParty/llamacpp/include/` |
| `ggml/include/*.h` | `ThirdParty/llamacpp/ggml/include/` |
| `build-static/src/<Config>/llama.lib` | `ThirdParty/llamacpp/lib/<Config>/` |
| `build-static/ggml/src/<Config>/ggml.lib` | `ThirdParty/llamacpp/lib/<Config>/` |
| `build-static/ggml/src/<Config>/ggml-base.lib` | `ThirdParty/llamacpp/lib/<Config>/` |
| `build-static/ggml/src/<Config>/ggml-cpu.lib` | `ThirdParty/llamacpp/lib/<Config>/` |
| `build-static/ggml/src/ggml-vulkan/<Config>/ggml-vulkan.lib` | `ThirdParty/llamacpp/lib/<Config>/` |

For Debug, also copy the `.pdb` file that sits next to each `.lib` (same folder, same name), so you can step into llama.cpp and avoid LNK4099 warnings.

The result should look like this:
```
ThirdParty/llamacpp/
    include/
        llama.h
        llama-cpp.h
    ggml/include/
        ggml*.h
        gguf.h
    lib/Release/
        llama.lib
        ggml.lib
        ggml-base.lib
        ggml-cpu.lib
        ggml-vulkan.lib
    lib/Debug/
        llama.lib
        llama.pdb
        ggml.lib
        ggml.pdb
        ggml-base.lib
        ggml-base.pdb
        ggml-cpu.lib
        ggml-cpu.pdb
        ggml-vulkan.lib
        ggml-vulkan.pdb
```

To use a backend other than Vulkan, build llama.cpp with that backend's flag (for example `-DGGML_CUDA=ON`), copy its lib instead, and edit the vulkan llamacpp block in `CMakeLists.txt` (the lib list and `find_package(Vulkan)`).

### 4. Build DiscoBot
```
cmake -B build or use cmake gui
cmake --build build --config Release
```
Or open `build/DiscoBot.sln` in Visual Studio. DiscoBot is already set as the startup project.

# Setting up your bot
Follow the DPP [guide](https://dpp.dev/creating-a-discord-bot.html) on how to setup a discord application.
Make sure to add permission for Message Content Intent.
Once done add new system environment variable for the Discord token and one for the path to the LLM .gguf
- DISCO_BOT_TOKEN -> should be ~70 characters of giberrish
- DISCO_BOT_LLM -> C:\Users\User\Workspace\Qwen\Qwen3.8-27B-FP8\Qwen3.8-27B-Q8_0.gguf
- note SERVER_DATA_DIR is set in the CMakeLists.txt to "${CMAKE_CURRENT_SOURCE_DIR}/data"


# Things to have a look

- Context window, temperature and sampler parameters can be configured in LLMEngine.cpp ```registerLLMServer```
- You can tune the reasoning strength using gReasoningEffort in LLMEngine.cpp
- Each channel can store a <ChannelName>.md file, updating the <channelName>.md file will trigger a full history reprocess
- Bot message are decoded by the llmEngine and stored in the kvcache during ```generateAnswer```. Right after we finish processing the answer, we forgot about it so that the next chatlog catchup retrieve its content. The chat history log is the source of truth, we don't want the bot to parse its messages twice.