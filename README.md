# DiscoBot

DiscoBot is a simple LLM project allowing you to host your local LLM in your discord servers.<br/>
Each discord channel has its own context, the bot do not remember things across channel and servers.<br/>
We use the [llamacpp](https://github.com/ggml-org/llama.cpp) for loading the LLM and the [DPP](https://dpp.dev/) library for interacting with discord.<br/>
Llamacpp is linked statically, we force people to build it manually with their custom configuration (Vulkan, SIMD, ...), the lib binaries need to be copied to _DiscoBot\ThirdParty\llamacpp_

## Things to have a look

- The bost has been tested and currently run on [Qwen3.8-27B](https://huggingface.co/Qwen/Qwen3.8-27B), the synthax has been formatted toward their [jinja](https://huggingface.co/Qwen/Qwen3.8-27B/blob/main/chat_template.jinja) template
- Context window, temperature and sampler parameters can be configured in LLMEngine.cpp ```registerLLMServer```
- Each channel can store a memory.md file, updating the <channelName>.md file will trigger a full history reprocess
- Bot message are decoded by the llmEngine and stored in the kvcache during ```generateAnswer```. Right after we made them forgot about their answer so that the next chatlog catchup retrieve its content. The chat history log is the source of truth, we don't want the bot to parse its messages twice.