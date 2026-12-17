#pragma once

#include <dpp/dpp.h>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

#include "Discord/Server.hpp"

class ICommand;
class LLMFormat;

struct llama_vocab;
struct llama_model;


// Stores the llama context at an instant
// Can be restored to forget about messages
// Bot should not keep its messages in memory, same for private DM
struct LlamaCheckpoint
{
    llama_pos memoryPos; // llama_memory_seq_pos_max(mem, 0) + 1;
    size_t tokenCountBefore; // server->m_llmTokens.size();
    std::vector<uint8_t> internalState; // llama_state_seq_get_data_ext(ctx, checkpoint.data(), checkpoint.size(), 0, LLAMA_STATE_SEQ_FLAGS_PARTIAL_ONLY);
    // If the cache was reset because not enough room, we don't restore
    uint32_t channelResetCounter;
};

// ---------------------- LLMEngine ----------------------
class LLMEngine
{
public:
    explicit LLMEngine(dpp::cluster* bot, std::filesystem::path llmPath);
    ~LLMEngine();

public:
    bool initialize();
    // Blocks the calling thread, processing queued commands until stop() is called.
    void runEventLoop();
    // Thread safe; run() returns once the command currently processed is done.
    void stopEventLoop();
    // destroy and free llm context
    void exit();

public:
    // Thread safe, can be called from any DPP callback.
    void requestInitServer(const dpp::guild& server);
    void requestPrompt(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const std::string& message);
    void requestCatchUp(const dpp::snowflake& guildId, const dpp::snowflake& channelId);
    void requestWipeServer(const dpp::snowflake& guildId);
    void requestPurgeServerCache(const dpp::user& user, const dpp::snowflake& guildId, const dpp::snowflake& channelId);
    void requestReloadServer(const dpp::snowflake& guildId, const dpp::snowflake& channelId);
    void requestPrivateMessage(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const dpp::user& targetUser, const std::string& message);
    bool isFullOfRequests();

    // Chatbot session
    void registerLLMServer(Server* server);
    // return false if there are not enough token space
    bool processMessages(Server* server, Channel* channel, const std::vector<dpp::message>& messages);
    // Saves the current channel's cache and loads the given channel's, when they differ
    void switchLLMChannel(Server* server, Channel* channel);
    void resetChannelCacheFromHistory(Server* server, Channel* channel);
    // Tokens of the channel's memory.md block, the prefix of its KV cache.
    std::vector<llama_token> loadMemoryTokens(Server* server, Channel* channel);
    // Tokens of the system user, use for reasoning parameters
    std::vector<llama_token> loadSystemTokens();
    // Generates the bot's next message in the active channel and keeps it in the KV cache.
    std::string generateAnswer(Server* server, Channel* channel, uint32_t maxWords = 256, bool hideThinking = false);
    bool processSystemMessage(Server* server, Channel* channel, std::string& message);

    LlamaCheckpoint takeLlamaCheckpoint(Server* server, Channel* channel);
    void restoreLLamaCheckpoint(Server* server, Channel* chanel, LlamaCheckpoint* checkPoint);

public:
    dpp::cluster* bot() { return m_bot; }

private:
    void push(std::unique_ptr<ICommand> command);

    // LLM cache
    // parseSpecial = true only for our own chat scaffolding (LLMFormat::systemHeader), never Discord content
    std::vector<llama_token> tokenize(const LLMFormat& text, bool parseSpecial = false) const;
    std::vector<llama_token> tokenizeChannelLog(const Channel& channel, size_t maxTokens) const;
    // wantLogits: request the logits of the last token, required to sample right after
    bool decodeTokens(llama_context* ctx, const llama_token* tokens, size_t count, bool wantLogits = false);
    void loadChannelCache(Server* server, Channel* channel);
    void saveChannelCache(llama_context* ctx, Channel* channel, const std::vector<llama_token>& tokens);

private:
    // Init
    dpp::cluster* m_bot;
    std::filesystem::path m_llmPath;

    // Model
    llama_model* m_model;
    llama_sampler* m_sampler;
    const llama_vocab* m_vocab;
    // Session
    std::unordered_map<dpp::snowflake, llama_context*> m_serverContext;

    // Event loop
    std::queue<std::unique_ptr<ICommand>> m_cmdQueue;
    std::mutex m_queueLock;
    std::condition_variable m_wakeUpCv;
    std::atomic<bool> m_running{ false };
};
