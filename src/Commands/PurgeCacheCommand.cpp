
#include "PurgeCacheCommand.hpp"
#include "CatchUpCommand.hpp"

#include "LLM/LLMEngine.hpp"
#include "Discord/Utility.hpp"

// ---------------------- Commands ----------------------

PurgeCacheCommand::PurgeCacheCommand(const dpp::user& user, const dpp::snowflake& guildId, const dpp::snowflake& channelId) :
    ICommand(PURGE),
    m_user(user),
    m_guildId(guildId),
    m_channelId(channelId)
{

}

void PurgeCacheCommand::process(LLMEngine* engine)
{
    Server* serverPtr = findServer(m_guildId);
    if (!serverPtr)
    {
        std::cerr << "Unknown server id: " << m_guildId << " in PromptCommand" << std::endl;
        return;
    }

    // 1. switch channel if not
    Channel* channelPtr = nullptr;
    for (uint32_t i = 0; i < serverPtr->channels.size(); i++)
    {
        if (serverPtr->channels[i].id == m_channelId) {
            channelPtr = &serverPtr->channels[i];
        }
    }

    if (!channelPtr)
    {
        std::cerr << "Unknown channel" << m_channelId << "in PromptCommand" << std::endl;
        return;
    }

    if (serverPtr->m_activeKVChannel != channelPtr)
    {
        engine->switchLLMChannel(serverPtr, channelPtr);
    }

    // 2. catchup history, logs and kv caches
    CatchUpCommand catchUpCommand = CatchUpCommand(m_guildId, m_channelId, true);
    catchUpCommand.process(engine);

    // 3. clear the cache and history logs
    serverPtr->purgeChannelMessages(channelPtr);
    
    // 4. add a new timestamped message, used to fix the future catchup commands
    dpp::message purgeMessage = createAdminMesssage(m_user, "don't account this message.");
    serverPtr->appendChannelMessages(channelPtr, { purgeMessage });

    // 5. reset the whole cache with the memory file
    engine->resetChannelCacheFromHistory(serverPtr, channelPtr);
}
