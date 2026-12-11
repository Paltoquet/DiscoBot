
#include "PrivateMessageCommand.hpp"
#include "CatchUpCommand.hpp"

#include "LLM/LLMEngine.hpp"
#include "Discord/Utility.hpp"

#include <iostream>

extern std::mutex gServerListLock;

// ---------------------- Commands ----------------------

PrivateMessageCommand::PrivateMessageCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const dpp::user& targetUser, const std::string& message) :
    ICommand(PRIVATE_DM),
    m_guildId(guildId),
    m_channelId(channelId),
    m_targetUser(targetUser),
    m_message(message)
{

}

void PrivateMessageCommand::process(LLMEngine* engine)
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
        std::cerr << "Unknown channel " << m_channelId << " in PromptCommand" << std::endl;
        return;
    }

    if (serverPtr->m_activeKVChannel != channelPtr)
    {
        engine->switchLLMChannel(serverPtr, channelPtr);
    }

    // 2. catchup history, logs and kv caches
    CatchUpCommand catchUpCommand = CatchUpCommand(m_guildId, m_channelId, true);
    catchUpCommand.process(engine);

    // 3. take a snapshot of the memory, we don't want the instruction to pollute the cache
    LlamaCheckpoint checkPoint = engine->takeLlamaCheckpoint(serverPtr, channelPtr);

    // 4. process a transient instruction message
    std::string instruction = "Your next message will be a private direct sent to ";
    instruction += m_targetUser.global_name;
    instruction += ", here are the user's instructions ";
    instruction += m_message;
    if (!engine->processSystemMessage(serverPtr, channelPtr, instruction))
    {
        engine->restoreLLamaCheckpoint(serverPtr, channelPtr, &checkPoint);
        std::cerr << "fail to process private message instruction " << m_message << " in PrivateMessageCommand" << std::endl;
        return;
    }

    // 5. generate answer
    std::string answer = engine->generateAnswer(serverPtr, channelPtr, 4000);

    std::cout << "***** private answer ***** \n";
    std::cout << answer << "\n";
    std::cout << "********************** \n";

    // 6. restore the checkpoint
    engine->restoreLLamaCheckpoint(serverPtr, channelPtr, &checkPoint);

    // 7. send response to bot
    dpp::cluster* bot = engine->bot();
    sendPrivateChunks(engine->bot(), m_targetUser, splitForDiscord( { answer }));
}
