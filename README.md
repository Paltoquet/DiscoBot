# DiscoBot

**DiscoBot** hosts your local LLM in your Discord servers.

- **Each Discord channel has its own context.** The bot does not remember anything across channels or servers.
- **[llama.cpp](https://github.com/ggml-org/llama.cpp)** runs the model and **[DPP](https://dpp.dev/)** talks to Discord.
- **llama.cpp is linked statically.** You build it yourself with the backend and options that suit your machine (Vulkan, CUDA, SIMD, ...), then copy the libs into `ThirdParty/llamacpp` (see [How to build](#how-to-build)).
- This project is aimed at programmer, it's not a standalone executable. No license, feel free to clone and fork for your own usage.

# Models tested

- **[Qwen3.8-27B](https://huggingface.co/Qwen/Qwen3.8-27B)**: the prompt format follows its [chat template](https://huggingface.co/Qwen/Qwen3.8-27B/blob/main/chat_template.jinja).
- **[Qwen4](https://huggingface.co/collections/Qwen/qwen4)**: recently added. **Needs llama.cpp from December 3, 2026 or later.**

You need the model as a **`.gguf`** file, the format llama.cpp loads. Either:
- download a ready-made one, for example [`ggml-org/Qwen4-35B-A3B-GGUF`](https://huggingface.co/ggml-org/Qwen4-35B-A3B-GGUF), or
- download the [original weights](https://huggingface.co/collections/Qwen/qwen4) and convert them with llama.cpp's `convert_hf_to_gguf.py`.
- There are some formatting discrepanciens between QWen 3.8 and QWen 4.0, you can have a look to ```#define QWEN_4_0``` in _DiscoBot\src\LLM\LLMFormat.cpp_. Migrating to a Jinja parser would be a nice feature, though doing it manually has been great learning.

> **Note:** Currently using QWen4.0 and some abliterated model on a amd ryzen ai max+ 395 with decent token per second, feels engaging enough.

# Features
- Multi channel bots, each discord channel has its own cache and history
- Can set memory.md file in each channel, allowing creative scenarios like a murder party role playing game
- set of Command is available to the admin of the servers:
    - reload: rebuilds the KV cache from the channel's history log and memory.md.
    - purge: clears the channel cache up to the current point and inserts a timestamp marker so earlier messages are ignored on the next turn.
    - pm 'user' 'message': ask the bot to send a private message to the user using the channel cache and the 'message' instructions

# Files

Everything the bot stores lives in the **`data/`** folder at the root of this repo:

| File | What it holds |
|---|---|
| `<ServerName>.json` | Description of the server's channels |
| `channel/<ChannelName>.jsonl` | Readable history log, used to rebuild the cache when needed |
| `channel/<ChannelName>.kv` | Saved KV cache, reloaded at startup |
| `channel/<ChannelName>.md` | *(optional)* Extra context for the bot |

```
data/
    Server1/
        Server1.json
        channel/
            Channel1.jsonl
            Channel1.kv
            Channel1.md        (optional)
            Channel2.jsonl
            ...
    Server2/
        channel/
            talkischeap.jsonl
            talkischeap.kv
```

**You can edit these files freely.** If a channel's `.md` file changes, the bot rebuilds that channel's KV cache from scratch.

# How to build

**Tested on Windows only** for now.

**Prerequisites:**
- **Visual Studio 2022** or newer, with the C++ workload
- **CMake 3.16+**
- **Git**
- **[Vulkan SDK](https://vulkan.lunarg.com/sdk/home)**, with `VULKAN_SDK` set. Required as `CMakeLists.txt` stands; see [Other backends](#other-backends) to use something else.

### 1. Build llama.cpp as a static library

```
git clone https://github.com/ggml-org/llama.cpp.git
cd llama.cpp
cmake -B build-static -DGGML_VULKAN=ON -DBUILD_SHARED_LIBS=OFF -DLLAMA_BUILD_TESTS=OFF
cmake --build build-static --config Release --target llama
cmake --build build-static --config Debug --target llama
```
Building the `llama` target also builds the ggml libraries it depends on.

### 2. Clone DiscoBot and DPP

```
git clone https://github.com/Paltoquet/DiscoBot.git
cd DiscoBot
git clone https://github.com/brainboxdotcc/DPP.git ThirdParty/DPP
git -C ThirdParty/DPP checkout c5b0ab84a76865cd108cab58335b28aef92a4db6
```

### 3. Copy llama.cpp into `ThirdParty/llamacpp`

DiscoBot already includes the headers. **Copy them again if your llama.cpp checkout is newer**, because headers and libs must come from the same version.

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

**For Debug, also copy the `.pdb` file next to each `.lib`** (same folder, same name), so you can step into llama.cpp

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

I advise to open the folder in cmake gui and configure your generator (Visual Studio), else you can open a terminal and
```
cmake -B build
cmake --build build --config Release
```

# Setting up your bot

1. Create a Discord application by following DPP's [guide](https://dpp.dev/creating-a-discord-bot.html).
2. In the Discord Developer Portal, under **Bot**, turn on **Message Content Intent**. Without it the bot cannot read messages.
3. Set two **system environment variables**:

| Variable | Value |
|---|---|
| `DISCO_BOT_TOKEN` | Your bot token, about 70 characters of gibberish. **Keep it secret.** |
| `DISCO_BOT_LLM` | Full path to your `.gguf` file, for example `C:\Users\User\Workspace\Qwen\Qwen3.8-27B-FP8\Qwen3.8-27B-Q8_0.gguf` |

> **Note:** the `data/` folder is fixed at build time. `CMakeLists.txt` sets the `DISCORD_DATA_DIR` option to `${CMAKE_CURRENT_SOURCE_DIR}/data`

If you want to iterate over models and bots, just change the string ```modelPath``` and ```token``` in main.cpp l:63

# Things to have a look at

- **Context window, temperature and sampler settings:** `registerLLMServer` in `LLMEngine.cpp`.
- **Reasoning strength:** `gReasoningEffort` in `LLMEngine.cpp`.
- **Channel memory:** editing a channel's `<ChannelName>.md` file triggers a full reprocessing of its history.
- **The chat history log is the source of truth.** The bot's replies are decoded by the LLM engine and stored in the KV cache during `generateAnswer`. As soon as a reply is done, the bot drops it from the cache, so the next history catch-up reads it back from the log. **The bot never processes its own messages twice.**