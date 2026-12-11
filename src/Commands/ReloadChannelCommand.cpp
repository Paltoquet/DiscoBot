
#include "ReloadChannelCommand.hpp"

#include "LLM/LLMEngine.hpp"

// ---------------------- Commands ----------------------

ReloadChannelCommand::ReloadChannelCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId) :
    ICommand(RELOAD),
    m_guildId(guildId),
    m_channelId(channelId)
{

}

void ReloadChannelCommand::process(LLMEngine* engine)
{
    Server* serverPtr = findServer(m_guildId);
    if (!serverPtr) {
        std::cerr << "Unknown server id: " << m_guildId << " in CatchUpCommand" << std::endl;
        return;
    }

    // 1. find the active channel
    Channel* channelPtr = nullptr;
    for (uint32_t i = 0; i < serverPtr->channels.size(); i++)
    {
        if (serverPtr->channels[i].id == m_channelId) {
            channelPtr = &serverPtr->channels[i];
        }
    }

    if (!channelPtr)
    {
        std::cerr << "Unknown Reload channel" << m_channelId << std::endl;
        return;
    }

    // 2. history log could be completly redownloaded
    // serverPtr->downloadChannelHistory(engine->bot(), channelPtr);

    // 3. reset the whole cache with the memory file
    engine->resetChannelCacheFromHistory(serverPtr, channelPtr);
}
