
#include "CatchUpCommand.hpp"

#include "LLM/LLMEngine.hpp"
#include "Discord/Utility.hpp"

#include <chrono>
#include <format>
#include <iostream>
#include <latch>

// ---------------------- Commands ----------------------

CatchUpCommand::CatchUpCommand(dpp::snowflake guildId, dpp::snowflake channelId) :
    ICommand(CATCH_UP),
    m_guildId(guildId),
    m_channelId(channelId)
{

}

void CatchUpCommand::process(LLMEngine* engine)
{
    Server* serverPtr = findServer(m_guildId);

    if (!serverPtr) {
        std::cerr << "Unknown server id: " << m_guildId << " in CatchUpCommand" << std::endl;
        return;
    }

    Channel* channelPtr = nullptr;
    for (uint32_t i = 0; i < serverPtr->channels.size(); i++)
    {
        if (serverPtr->channels[i].id == m_channelId) {
            channelPtr = &serverPtr->channels[i];
        }
    }

    if (!channelPtr)
    {
        std::cerr << "Unknown CatchUp channel" << m_channelId << std::endl;
        return;
    }

    std::latch done(1);
    std::vector<dpp::message> results;

    auto fetch = [](dpp::cluster* bot, dpp::snowflake channelId, time_t since,
        std::vector<dpp::message>* out, std::latch* done) -> dpp::job {
            try {
                *out = co_await fetchAllMessagesSince(*bot, channelId, since);
            }
            catch (const std::exception& e) {
                std::cerr << "Failed to fetch history of channel " << channelId << ": " << e.what() << "\n";
            }
            done->count_down();
        };

    // add an extra + 1 second to avoid retrieving the lastMessageSent 
    fetch(engine->bot(), m_channelId, channelPtr->lastMessageSent + 1, &results, &done);

    done.wait();

    // append all the content to the channel json file
    serverPtr->appendChannelMessages(channelPtr, results);

    // Post the catch up in the channel it was requested from
    std::vector<std::string> lines;
    lines.reserve(results.size() + 1);
    if (results.empty())
    {
        lines.push_back("Nothing new since the last catch up.");
    }
    else
    {
        lines.push_back(std::format("**Catch up: {} new message(s)**", results.size()));
        for (const dpp::message& msg : results)
        {
            auto utc_sec = std::chrono::floor<std::chrono::seconds>(
                std::chrono::system_clock::from_time_t(msg.sent));
            const std::string& author = msg.author.global_name.empty() ? msg.author.username : msg.author.global_name;
            lines.push_back(std::format("`{:%Y-%m-%d %H:%M}` **{}**: {}", utc_sec, author, msg.content));
        }
    }
    sendChunks(engine->bot(), m_channelId, splitForDiscord(lines));

#ifdef _DEBUG
    std::cout << "catch up content:" << std::endl;
    for (auto msg : results)
    {
        std::cout << msg.author.global_name << ": " << msg.content << std::endl;
    }
#endif
}
