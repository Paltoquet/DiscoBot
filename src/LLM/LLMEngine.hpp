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

// ---------------------- LLMEngine ----------------------
class LLMEngine
{
public:
    explicit LLMEngine(dpp::cluster* bot);
    ~LLMEngine();

public:
    void initialize();
    // Blocks the calling thread, processing queued commands until stop() is called.
    void run();
    // Thread safe; run() returns once the command currently processed is done.
    void stop();

public:
    // Thread safe, can be called from any DPP callback.
    void requestInitServer(const dpp::guild& server);
    void requestResponse(const dpp::slashcommand_t& event, std::string prompt);
    void requestCatchUp(dpp::snowflake guildId, dpp::snowflake channelId);
    void requestWipeServer(dpp::snowflake guildId);

public:
    dpp::cluster* bot() { return m_bot; }

private:
    void push(std::unique_ptr<ICommand> command);

private:
    dpp::cluster* m_bot;
    std::queue<std::unique_ptr<ICommand>> m_cmdQueue;
    std::mutex m_queueLock;
    std::condition_variable m_wakeUpCv;
    std::atomic<bool> m_running{ false };
};
