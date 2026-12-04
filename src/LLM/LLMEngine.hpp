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

struct llama_vocab;
struct llama_model;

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
    void requestResponse(const dpp::slashcommand_t& event, std::string prompt);
    void requestCatchUp(dpp::snowflake guildId, dpp::snowflake channelId);
    void requestWipeServer(dpp::snowflake guildId);

    // Chatbot session
    void registerLLMServer(Server* server);
    // Saves the current channel's cache and loads the given channel's, when they differ
    void switchLLMChannel(Server* server, Channel* channel);

public:
    dpp::cluster* bot() { return m_bot; }

private:
    void push(std::unique_ptr<ICommand> command);

    // LLM cache
    std::vector<llama_token> tokenize(const std::string& text) const;
    std::vector<llama_token> tokenizeChannelLog(const Channel& channel, size_t maxTokens) const;
    bool decodeTokens(llama_context* ctx, const llama_token* tokens, size_t count);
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
