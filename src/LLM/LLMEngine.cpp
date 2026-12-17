
#include "LLMEngine.hpp"
#include "LLMFormat.hpp"

#include "llama.h"

#include "Commands/InitServerCommand.hpp"
#include "Commands/CatchUpCommand.hpp"
#include "Commands/WipeServerCommand.hpp"
#include "Commands/PromptCommand.hpp"
#include "Commands/PurgeCacheCommand.hpp"
#include "Commands/ReloadChannelCommand.hpp"
#include "Commands/PrivateMessageCommand.hpp"

#include "Discord/Utility.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <format>
#include <fstream>
#include <iostream>

#include <json.hpp>

const uint32_t gContextWindowSize = 32768;
// When the KV cache is full, llamacpp can't process token anymore, we need to make some room.
// Dropping 25% should be sufficient.
const float gTokenPercentageToDropWhenFull = 0.25f;
const uint32_t gSimultaneousCommandLimit = 3;

// Qwen 3.8 supports reasoning strength, for fast messages and avoid the model looping use Low
// Qwen 3.8 comes with official support for reasoning_effort, which can be used to adjust reasoning depth and control cost :
// - xhigh(default) : for complex tasks demanding thorough analysis
// - medium : balancing accuracy and speed
// - low : efficient reasoning optimizing for speed and cost
ReasoningEffort gReasoningEffort = ReasoningEffort::LOW;

// llama.cpp takes char paths as UTF-8; channel names often have accents or emoji
static std::string utf8String(const std::filesystem::path& path)
{
    std::u8string s = path.u8string();
    return std::string(s.begin(), s.end());
}

// ---------------------- Constructor ----------------------

LLMEngine::LLMEngine(dpp::cluster* bot, std::filesystem::path llmPath) :
    m_bot(bot),
    m_llmPath(llmPath)
{
}

LLMEngine::~LLMEngine()
{

}

// ---------------------- Methods ----------------------

bool LLMEngine::initialize()
{
    // 1. Initialize the llama backend
    llama_backend_init();

    // 2. Load the GGUF model
    llama_model_params model_params = llama_model_default_params();
    model_params.n_gpu_layers = 99; // Offload layers to GPU if available; 0 for CPU-only

    // TODO add all the parameters for speedup

    m_model = llama_model_load_from_file(m_llmPath.string().c_str(), model_params);
    if (!m_model) {
        std::cerr << "Error: failed to load model from " << m_llmPath << std::endl;
        llama_backend_free();
        return false;
    }

    // Vocab is responsible to convert token to readable text
    m_vocab = llama_model_get_vocab(m_model);

    // Parameters from https://huggingface.co/Qwen/Qwen3.8-27B
    // We recommend using the following sets of sampling parameters for generation:
    //  Thinking Mode : temperature = 1.0, top_p = 0.95, top_k = 20, min_p = 0.0, presence_penalty = 0.0, repetition_penalty = 1.0

    // pick the next token from the score the model outputed
    m_sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
    // how many samples to keep
    llama_sampler_chain_add(m_sampler, llama_sampler_init_top_k(20));
    // penalize tokens already generated, after top_k: scanning the full vocabulary is slow
    llama_sampler_chain_add(m_sampler, llama_sampler_init_penalties(
        llama_vocab_n_tokens(m_vocab),
        64,     // penalty_last_n: look at the last 64 generated tokens
        1.0f,   // penalty_repeat: 1.0 = disabled (Qwen3.8 card: repetition_penalty=1.0)
        0.0f,   // penalty_freq: 0.0 = disabled
        0.0f)); // penalty_present: 0.0 = disabled (Qwen3.8 card: presence_penalty=0.0)
    // which samples to keep
    llama_sampler_chain_add(m_sampler, llama_sampler_init_top_p(0.95f, 1));
    llama_sampler_chain_add(m_sampler, llama_sampler_init_min_p(0.0f, 1));
    // temperature
    llama_sampler_chain_add(m_sampler, llama_sampler_init_temp(1.0f));
    llama_sampler_chain_add(m_sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

    return true;
}

void LLMEngine::registerLLMServer(Server* server)
{
    llama_context_params ctx_params = llama_context_default_params();
    // context window size, maximum number of tokens the context can hold at once
    // n_ctx     KV per server   Messages, roughly      Full re - read at ~300 tok / s
    // 32k         ~2.1 GiB           700–1,500                  ~2 min
    ctx_params.n_ctx = gContextWindowSize;
    // maximum number of token you want to decode at a time
    ctx_params.n_batch = 2048;
    // tokens the GPU actually processes per step
    ctx_params.n_ubatch = 512;
    // one conversation per context, switching channel switch cache
    ctx_params.n_seq_max = 1;

    // other solution would be to use a single context for all servers and use llama_state_seq_set_data with offet to the server cache data
    // see n_seq_max and llama_seq_id
    server->m_llmContext = llama_init_from_model(m_model, ctx_params);
    if (!server->m_llmContext) {
        std::cerr << "Failed to create the llama context for server " << server->name << "\n";
        return;
    }

    // Fill the cache with the channel that got the latest message.
    Channel* latestChannel = server->channels.empty() ? nullptr : &server->channels[0];
    for (uint32_t i = 0; i < server->channels.size(); i++)
    {
        Channel* candidateChannel = &server->channels[i];
        if (candidateChannel->lastMessageSent > latestChannel->lastMessageSent)
        {
            latestChannel = candidateChannel;
        }
    }

    switchLLMChannel(server, latestChannel);
}

bool LLMEngine::processMessages(Server* server, Channel* channel, const std::vector<dpp::message>& messages)
{
    const dpp::snowflake botId = m_bot->me.id;
    std::vector<llama_token> tokens;
    std::vector<llama_token> userHeader = tokenize(LLMFormat::userHeader(), true);
    std::vector<llama_token> userEnd = tokenize(LLMFormat::userEnd(), true);
    std::vector<llama_token> assitantHeader = tokenize(LLMFormat::assistantNoThinkingHeader(), true);
    std::vector<llama_token> assitantEnd = tokenize(LLMFormat::assistantEnd(), true);
    // tokens = tokenize(LLMFormat::userHeader(), true);

    auto beginUserTurn = [&tokens, &userHeader]() {
        tokens.insert(tokens.end(), userHeader.begin(), userHeader.end());
    };

    auto endUserTurn = [&tokens, &userEnd]() {
        tokens.insert(tokens.end(), userEnd.begin(), userEnd.end());
    };

    auto beginAssistantTurn = [&tokens, &assitantHeader]() {
        tokens.insert(tokens.end(), assitantHeader.begin(), assitantHeader.end());
    };

    auto endAssistantTurn = [&tokens, &assitantEnd]() {
        tokens.insert(tokens.end(), assitantEnd.begin(), assitantEnd.end());
    };

    beginUserTurn();

    for (uint32_t i = 0; i < messages.size(); i++)
    {
        bool isBotMessage = messages.at(i).author.id == botId;
        if (isBotMessage)
        {
            endUserTurn();
            beginAssistantTurn();
        }

        LLMFormat currentEntry = LLMFormat::fromDiscordMessage(messages.at(i));
        std::vector<llama_token> currentTokens = tokenize(currentEntry);
        tokens.insert(tokens.end(), currentTokens.begin(), currentTokens.end());

        if (isBotMessage)
        {
            endAssistantTurn();
            beginUserTurn();
        }
    }

    endUserTurn();

    // check if KV cache is big enough
    if (gContextWindowSize <= (server->m_llmTokens.size() + tokens.size()))
    {
        return false;
    }

    decodeTokens(server->m_llmContext, tokens.data(), tokens.size());
    server->m_llmTokens.insert(server->m_llmTokens.end(), tokens.begin(), tokens.end());
    return true;
}

bool LLMEngine::processSystemMessage(Server* server, Channel* channel, std::string& message)
{
    std::vector<llama_token> systemHeader = tokenize(LLMFormat::systemHeader(), true);
    std::vector<llama_token> systemEnd = tokenize(LLMFormat::userEnd(), true);

    std::vector<llama_token> tokens = tokenize(LLMFormat::systemInstruction(message));
    tokens.insert(tokens.begin(), systemHeader.begin(), systemHeader.end());
    tokens.insert(tokens.end(), systemEnd.begin(), systemEnd.end());
    // check if KV cache is big enough
    if (gContextWindowSize <= (server->m_llmTokens.size() + tokens.size()))
    {
        return false;
    }

    decodeTokens(server->m_llmContext, tokens.data(), tokens.size());
    server->m_llmTokens.insert(server->m_llmTokens.end(), tokens.begin(), tokens.end());
    return true;
}

void LLMEngine::switchLLMChannel(Server* server, Channel* channel)
{
    if (server->m_activeKVChannel == channel || channel == nullptr) {
        return;
    }

    if (server->m_llmCacheDirty) {
        saveChannelCache(server->m_llmContext, server->m_activeKVChannel, server->m_llmTokens);
        server->m_llmCacheDirty = false;
    }
    loadChannelCache(server, channel);
    server->m_activeKVChannel = channel;
}

std::string LLMEngine::generateAnswer(Server* server, Channel* channel, uint32_t maxWords, bool hideThinking)
{
    llama_context* ctx = server->m_llmContext;
    // 1. Open the bot's turn with the same "[date] author: " prefix as the history,
    const dpp::user& me = m_bot->me;
    const std::string botName = me.global_name.empty() ? me.username : me.global_name;

    std::vector<llama_token> headerTokens = tokenize(LLMFormat::assistantThinkingHeader(), true);
    const std::vector<llama_token> endTokens = tokenize(LLMFormat::assistantEnd(), true);

    // Rough budget, ~2 tokens per word. Not enough room: reload the newest part of the history
    const size_t nCtx = llama_n_ctx(ctx);
    const size_t budget = headerTokens.size() + size_t(maxWords) * 2 + endTokens.size();
    const size_t charPerWord = 8;
    const size_t charBudget = maxWords * charPerWord;
    if (server->m_llmTokens.size() + budget >= nCtx)
    {
        resetChannelCacheFromHistory(server, channel);
    }

    // Keep the cache position, after the reset above which moves it
    LlamaCheckpoint checkPoint = takeLlamaCheckpoint(server, channel);

    // Rollback the cache to before the bot answer.
    // The posted answer comes back with the next catch up: the history log is the source of truth,
    // even for the bot, the answer must not be decoded twice.
    auto rollback = [&]()
    {
        restoreLLamaCheckpoint(server, channel, &checkPoint);
    };

    if (!decodeTokens(ctx, headerTokens.data(), headerTokens.size(), true))
    {
        std::cerr << "generateAnswer: failed to decode the answer header\n";
        rollback();
        return {};
    }
    server->m_llmTokens.insert(server->m_llmTokens.end(), headerTokens.begin(), headerTokens.end());

    // 2. Sample token by token, each accepted token is decoded so the next one can be sampled
    llama_sampler_reset(m_sampler);
    std::string answer;
    std::string generatedWord;
    // allocate enough room for the word
    generatedWord.resize(64);
    uint32_t words = 0;
    bool inWord = false;

    while (server->m_llmTokens.size() + endTokens.size() < nCtx)
    {
        // -1 means the last logit entry
        const llama_token token = llama_sampler_sample(m_sampler, ctx, -1);
        if (llama_vocab_is_eog(m_vocab, token))
        {
            break;
        }

        // special = false: never render control tokens in a Discord message
        // switch to true so we can remove the <think> stuff and add a bit of formatting
        bool generateControlToken = true;
        int32_t n = llama_token_to_piece(m_vocab, token, generatedWord.data(), int32_t(generatedWord.size()), 0, generateControlToken);
        // n > 0 buffer was big enough, < 0 need to be reallocated
        if (n < 0)
        {
            generatedWord.resize(-n);
            n = llama_token_to_piece(m_vocab, token, generatedWord.data(), int32_t(generatedWord.size()), 0, generateControlToken);
        }
        generatedWord.resize(n);

        // The model started a new "[date] author:" line: it is writing someone else's message
        answer += generatedWord;

        // update the kv cache
        if (!decodeTokens(ctx, &token, 1, true))
        {
            std::cerr << "generateAnswer: failed to decode a generated token\n";
            break;
        }
        server->m_llmTokens.push_back(token);

        // reach end
        if (answer.size() > charBudget)
        {
            break;
        }
    }

    // 3. Remove the answer from the cache, it comes back through the catch up
    rollback();

    // 4. Format the <think> </think> reasoning into Discord subtext lines
    // -# 💭 ...
    // -# 💭 ...
    if (!hideThinking)
    {
        formatThinkingTokens(answer);
    }
    else
    {
        removeThinking(answer);
    }
    // 5. remove potential "[2026-12-10 hh:mm:ss] BotName:" added by the bot
    stripMessagingTokens(answer, botName);

    return answer;
}

LlamaCheckpoint LLMEngine::takeLlamaCheckpoint(Server* server, Channel* channel)
{
    LlamaCheckpoint checkPoint;
    llama_context* ctx = server->m_llmContext;
    llama_memory_t mem = llama_get_memory(ctx);

    checkPoint.memoryPos = llama_memory_seq_pos_max(mem, 0) + 1;
    checkPoint.tokenCountBefore = server->m_llmTokens.size();
    // Checkpoint for the rollback. Hybrid models (qwen35) have recurrent layers: their state is a
    // running summary of the whole sequence (a small matrix), llama_memory_seq_rm can't cut this.
    // PARTIAL_ONLY copies only that recurrent state (a few dozen MB), not the attention KV cache.
    checkPoint.internalState = std::vector<uint8_t>(llama_state_seq_get_size_ext(ctx, 0, LLAMA_STATE_SEQ_FLAGS_PARTIAL_ONLY));
    checkPoint.channelResetCounter = channel->cacheResetCounter;
    llama_state_seq_get_data_ext(ctx, checkPoint.internalState.data(), checkPoint.internalState.size(), 0, LLAMA_STATE_SEQ_FLAGS_PARTIAL_ONLY);
    return checkPoint;
}

void LLMEngine::restoreLLamaCheckpoint(Server* server, Channel* channel, LlamaCheckpoint* checkPoint)
{
    // avoid restoring a checkpoint after a resetChannelCacheFromHistory
    if (channel->cacheResetCounter > checkPoint->channelResetCounter)
    {
        llama_context* ctx = server->m_llmContext;
        llama_memory_t mem = llama_get_memory(ctx);
        // Qwen use 2 style of layers:
            // - Attention layer: storing a full KV cache, restoring means calling llama_memory_seq_rm
            // - Reccurent layer: a small self updating matrix, it can't be cut, the answer is undone by restoring a snapshot llama_state_seq_set_data_ext
        const bool restored = checkPoint->internalState.empty() ||
            llama_state_seq_set_data_ext(ctx, checkPoint->internalState.data(), checkPoint->internalState.size(), 0, LLAMA_STATE_SEQ_FLAGS_PARTIAL_ONLY) != 0;

        if (restored && llama_memory_seq_rm(mem, 0, checkPoint->memoryPos, -1))
        {
            server->m_llmTokens.resize(checkPoint->tokenCountBefore);
            return;
        }

        // Slow but always correct: rebuild from the log, which doesn't contain the answer yet
        std::cerr << "generateAnswer: rollback failed, rebuilding the cache of #" << channel->name << "\n";
        resetChannelCacheFromHistory(server, channel);
    }
}

// ---------------------- LLM cache ----------------------

std::vector<llama_token> LLMEngine::tokenize(const LLMFormat& text, bool parseSpecial) const
{
    // parseSpecial = false for Discord content: users must not be able to inject control tokens like <|im_start|>
    const int32_t tokenCount = llama_tokenize(m_vocab, text.data(), int32_t(text.size()), nullptr, 0, false, parseSpecial);
    // llama_tokenize return a negative value on error, intended
    assert(tokenCount <= 0);
    std::vector<llama_token> tokens(-tokenCount);
    llama_tokenize(m_vocab, text.data(), int32_t(text.size()), tokens.data(), -tokenCount, false, parseSpecial);
    return tokens;
}

std::vector<llama_token> LLMEngine::tokenizeChannelLog(const Channel& channel, size_t maxTokens) const
{
    std::ifstream in(channel.discussionPath, std::ios::binary);
    if (!in) {
        std::cerr << "Failed to open " << channel.discussionPath << " for reading\n";
        return {};
    }

    // One line per message, oldest first (see messageToJson)
    const dpp::user& me = m_bot->me;
    std::string botName = me.global_name.empty() ? me.username : me.global_name;
    std::vector<LLMFormat> lines;
    std::vector<bool> isBotMessages;
    for (std::string line; std::getline(in, line);) {
        nlohmann::json msg = nlohmann::json::parse(line, nullptr, false);
        if (msg.is_discarded()) {
            continue;
        }
        // lines.push_back(std::format("[{}] {}: {}\n",
            // msg.value("dateUTC", std::string()), msg.value("author", std::string()), msg.value("content", std::string())));
        const std::string& author = msg.value("author", std::string());
        lines.push_back(LLMFormat::fromJSON(msg));
        isBotMessages.push_back(author.compare(botName) == 0);
    }
    std::vector<llama_token> userHeader = tokenize(LLMFormat::userHeader(), true);
    std::vector<llama_token> userEnd = tokenize(LLMFormat::userEnd(), true);
    std::vector<llama_token> assitantHeader = tokenize(LLMFormat::assistantNoThinkingHeader(), true);
    std::vector<llama_token> assitantEnd = tokenize(LLMFormat::assistantEnd(), true);

    auto beginUserTurn = [&userHeader](std::vector<llama_token>& tokens) {
        tokens.insert(tokens.end(), userHeader.begin(), userHeader.end());
    };

    auto endUserTurn = [&userEnd](std::vector<llama_token>& tokens) {
        tokens.insert(tokens.end(), userEnd.begin(), userEnd.end());
    };

    auto beginAssistantTurn = [&assitantHeader](std::vector<llama_token>& tokens) {
        tokens.insert(tokens.end(), assitantHeader.begin(), assitantHeader.end());
    };

    auto endAssistantTurn = [&assitantEnd](std::vector<llama_token>& tokens) {
        tokens.insert(tokens.end(), assitantEnd.begin(), assitantEnd.end());
    };

    // read token until limit is reached, newest are always kept -> reverse iterator
    std::vector<llama_token> tokens;
    tokens.reserve(maxTokens);
    size_t tokenLimit = maxTokens - userHeader.size();

    // done in reverse to make sure we don t go over budget
    tokens.insert(tokens.end(), userEnd.rbegin(), userEnd.rend());

    for(int i = static_cast<int>(lines.size()) - 1; i >= 0; i--)
    {
        std::vector<llama_token> lineTokens;
        if (isBotMessages.at(i)) {
            endUserTurn(lineTokens);
            beginAssistantTurn(lineTokens);
        }

        const std::vector<llama_token>& tokenizedLine = tokenize(lines.at(i));
        lineTokens.insert(lineTokens.end(), tokenizedLine.begin(), tokenizedLine.end());

        if (isBotMessages.at(i)) {
            endAssistantTurn(lineTokens);
            beginUserTurn(lineTokens);
        }

        // stop if reached limit
        if (tokens.size() + lineTokens.size() > tokenLimit) {
            break;
        }
        // Newest line first, each reversed; the final reverse restores order
        tokens.insert(tokens.end(), lineTokens.rbegin(), lineTokens.rend());
    }

    // begin/end initial user turn
    tokens.insert(tokens.end(), userHeader.rbegin(), userHeader.rend());

    // put history back from old to newest
    std::reverse(tokens.begin(), tokens.end());

    return tokens;
}

bool LLMEngine::decodeTokens(llama_context* ctx, const llama_token* tokens, size_t count, bool wantLogits)
{
    llama_batch_ext* batch = llama_batch_ext_init(ctx);
    // how much token can be processed per batch
    const size_t chunk = llama_n_batch(ctx);
    // return the most recent token index in the loaded sequence, -1 if empty
    // it's an index so adding +1 for the new one.
    llama_pos pos = llama_memory_seq_pos_max(llama_get_memory(ctx), 0) + 1;

    bool successfull = true;
    for (size_t i = 0; i < count && successfull; i += chunk) {
        llama_batch_ext_clear(batch);
        const size_t n = std::min(chunk, count - i);
        for (size_t j = 0; j < n; j++, pos++) {
            const int32_t idx = llama_batch_ext_add_token(batch, 0, tokens[i + j]);
            // setting the pos for every token, this is the standard way to support M-RoPE (Multimodal Rotary Position Embedding) model
            // those models can take token of arbitrary dimensions, the position is no longuer a contiguous auto increment index
            llama_batch_ext_set_pos(batch, idx, &pos);
            if (wantLogits && i + j == count - 1)
            {
                llama_batch_ext_set_output_logits(batch, idx, true);
            }
        }
        successfull = llama_process(ctx, LLAMA_PROCESS_TYPE_DECODE, batch) == 0;
    }

    llama_batch_ext_free(batch);
    return successfull;
}

void LLMEngine::loadChannelCache(Server* server, Channel* channel)
{
    llama_context* ctx = server->m_llmContext;
    llama_memory_t mem = llama_get_memory(ctx);
    llama_memory_clear(mem, true);

    // 1. load the existing cache if existing
    std::error_code ec;
    if (std::filesystem::exists(channel->kvCachePath, ec)) {
        const std::string path = utf8String(channel->kvCachePath);

        // First call with no buffer only reads the token count, the second loads the state
        size_t cachedCount = 0;
        llama_state_seq_load_file(ctx, path.c_str(), 0, nullptr, 0, &cachedCount);

        if (cachedCount)
        {
            std::vector<llama_token> cached(cachedCount);
            size_t byteread = llama_state_seq_load_file(ctx, path.c_str(), 0, cached.data(), cached.size(), &cachedCount);
            cached.resize(cachedCount);

            if (byteread <= 0)
            {
                // Unreadable file, rebuild from the log
                std::cerr << "Failed to load Kv cache " << channel->kvCachePath << ", rebuilding from the history log\n";
            }

            // The cache must start with the current memory, otherwise memory.md changed since the save
            std::vector<llama_token> memoryTokens = loadMemoryTokens(server, channel);
            // do the same for the system parameters
            const std::vector<llama_token> systemTokens = loadSystemTokens();
            memoryTokens.insert(memoryTokens.end(), systemTokens.begin(), systemTokens.end());

            const bool memoryUpToDate = cached.size() >= memoryTokens.size() &&
                std::equal(memoryTokens.begin(), memoryTokens.end(), cached.begin());

            if (byteread > 0 && memoryUpToDate) {
                std::cout << "KV cache for #" << channel->name << ": " << cachedCount << " tokens loaded from disk" << std::endl;
                server->m_llmTokens = std::move(cached);
                server->m_llmCacheDirty = false;
                return;
            }

            if (byteread > 0) {
                std::cout << " ################################# " << std::endl;
                std::cout << "Memory of #" << channel->name << " changed, rebuilding the KV cache\n";
                std::cout << " ################################# " << std::endl;
            }
        }
        llama_memory_clear(mem, true);
    }

    // 2. No usable cache: tokenize the memory and the history log and decode them.
    resetChannelCacheFromHistory(server, channel);
}

void LLMEngine::resetChannelCacheFromHistory(Server* server, Channel* channel)
{
    llama_context* ctx = server->m_llmContext;
    // decodeTokens appends after the last position: start from an empty cache, it may be full
    llama_memory_clear(llama_get_memory(ctx), true);
    server->m_llmTokens.clear();

    // Keep a quarter of the window free for the prompt and the reply (reasoning included)
    // const size_t budget = llama_n_ctx(ctx) - llama_n_ctx(ctx) / 4;
    const size_t maxTokens = gContextWindowSize * (1.0f - gTokenPercentageToDropWhenFull);

    // memory.md tokens, guideline
    std::vector<llama_token> tokens = loadMemoryTokens(server, channel);
    // system instructions, reasoning_effort
    std::vector<llama_token> systemTokens = loadSystemTokens();
    tokens.insert(tokens.end(), systemTokens.begin(), systemTokens.end());

    // history tokens fill the remaining budget
    const std::vector<llama_token> history = tokenizeChannelLog(*channel, maxTokens - tokens.size());
    tokens.insert(tokens.end(), history.begin(), history.end());

    if (!decodeTokens(ctx, tokens.data(), tokens.size())) {
        std::cerr << "Failed to decode the history of channel " << channel->name << "\n";
        llama_memory_t mem = llama_get_memory(ctx);
        llama_memory_clear(mem, true);
        channel->cacheResetCounter++;
        server->m_llmTokens.clear();
        server->m_llmCacheDirty = false;
        return;
    }

    std::cout << "KV cache for #" << channel->name << ": " << tokens.size() << " tokens decoded from the log\n";
    channel->cacheResetCounter++;
    server->m_llmTokens = std::move(tokens);
    server->m_llmCacheDirty = true;
}

void LLMEngine::saveChannelCache(llama_context* ctx, Channel* channel, const std::vector<llama_token>& tokens)
{
    const std::string path = utf8String(channel->kvCachePath);
    if (llama_state_seq_save_file(ctx, path.c_str(), 0, tokens.data(), tokens.size()) == 0) {
        std::cerr << "Failed to save the KV cache to " << channel->kvCachePath << "\n";
        return;
    }
}

std::vector<llama_token> LLMEngine::loadMemoryTokens(Server* server, Channel* channel)
{
    // No memory yet is the normal case for a new channel, not an error
    std::error_code ec;
    const uintmax_t fileSize = std::filesystem::file_size(channel->memoryPath, ec);
    if (ec || fileSize == 0)
    {
        std::cout << "no memory file for " << channel->name << std::endl;
        return {};
    }

    // Read the whole file in one go
    std::ifstream in(channel->memoryPath, std::ios::binary);
    std::string text(static_cast<size_t>(fileSize), '\0');
    if (!in.read(text.data(), std::streamsize(text.size())))
    {
        std::cerr << "Failed to read " << channel->memoryPath << ", channel memory ignored\n";
        return {};
    }

    std::erase(text, '\r');
    const size_t first = text.find_first_not_of(" \t\n");
    if (first == std::string::npos)
    {
        return {};
    }
    const size_t last = text.find_last_not_of(" \t\n");
    text = text.substr(first, last - first + 1);

    std::vector<llama_token> tokens = tokenize(LLMFormat::formatMemory(channel->name, text), true);

    return tokens;
}

std::vector<llama_token> LLMEngine::loadSystemTokens()
{
    // see your model template jinja file
    return tokenize(LLMFormat::systemHeader(gReasoningEffort), true);
}

void LLMEngine::exit()
{
    // llama_sampler_free(smpl);
    // llama_free(ctx);

    llama_sampler_free(m_sampler);
    llama_model_free(m_model);
    llama_backend_free();
}

// ---------------------- Event Loop ----------------------

void LLMEngine::push(std::unique_ptr<ICommand> command)
{
    {
        std::lock_guard<std::mutex> lock(m_queueLock);
        m_cmdQueue.push(std::move(command));
    }
    // Notify after unlocking so the woken thread doesn't block on the mutex again.
    m_wakeUpCv.notify_one();
}

bool LLMEngine::isFullOfRequests()
{
    return m_cmdQueue.size() > gSimultaneousCommandLimit;
}

void LLMEngine::requestInitServer(const dpp::guild& server)
{
    push(std::make_unique<InitServerCommand>(server));
}

void LLMEngine::requestPrompt(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const std::string& message)
{
    push(std::make_unique<PromptCommand>(guildId, channelId, message));
}

void LLMEngine::requestCatchUp(const dpp::snowflake& guildId, const dpp::snowflake& channelId)
{
    push(std::make_unique<CatchUpCommand>(guildId, channelId));
}

void LLMEngine::requestWipeServer(const dpp::snowflake& guildId)
{
    push(std::make_unique<WipeServerCommand>(guildId));
}

void LLMEngine::requestPurgeServerCache(const dpp::user& user, const dpp::snowflake& guildId, const dpp::snowflake& channelId)
{
    push(std::make_unique<PurgeCacheCommand>(user, guildId, channelId));
}

void LLMEngine::requestReloadServer(const dpp::snowflake& guildId, const dpp::snowflake& channelId)
{
    push(std::make_unique<ReloadChannelCommand>(guildId, channelId));
}

void LLMEngine::requestPrivateMessage(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const dpp::user& targetUser, const std::string& message)
{
    push(std::make_unique<PrivateMessageCommand>(guildId, channelId, targetUser, message));
}

void LLMEngine::stopEventLoop()
{
    std::lock_guard<std::mutex> lock(m_queueLock);
    m_running = false;
    m_wakeUpCv.notify_all();
}

void LLMEngine::runEventLoop()
{
    m_running = true;

    while (m_running)
    {
        std::unique_ptr<ICommand> command;
        {
            std::unique_lock<std::mutex> lock(m_queueLock);

            // Loop re-checks condition after any wakeup, including spurious wakeups.
            while (m_cmdQueue.empty() && m_running) {
                m_wakeUpCv.wait(lock);
            }

            if (!m_running) {
                break;
            }

            command = std::move(m_cmdQueue.front());
            m_cmdQueue.pop();
        }

        try {
            command->process(this);
        }
        catch (const std::exception& e) {
            std::cerr << "LLMEngine: command " << int(command->type()) << " failed: " << e.what() << "\n";
        }
    }
}
