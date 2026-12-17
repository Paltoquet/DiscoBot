
#include "PromptCommand.hpp"
#include "CatchUpCommand.hpp"

#include "LLM/LLMEngine.hpp"
#include "Discord/Utility.hpp"
#include "Discord/TypingIndicator.hpp"

#include <iostream>

extern std::mutex gServerListLock;

// ---------------------- Commands ----------------------

PromptCommand::PromptCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId, const std::string& message) :
    ICommand(PROMPT),
    m_guildId(guildId),
    m_channelId(channelId),
    m_message(message)
{

}

void PromptCommand::process(LLMEngine* engine)
{
    TypingIndicator typingIndicator = TypingIndicator(engine->bot(), m_channelId);
    typingIndicator.startTyping();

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

    // 3. generate answer
    bool hideThinking = channelPtr->name.find("murder_party") != std::string::npos;
    std::string answer = engine->generateAnswer(serverPtr, channelPtr, 4000, hideThinking);

    std::cout << "***** bot answer ***** \n";
    std::cout << answer << "\n";
    std::cout << "********************** \n";

    // 4. send response to bot
    sendChunks(engine->bot(), m_channelId, splitForDiscord( { answer }));
}
