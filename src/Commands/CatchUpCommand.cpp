
#include "CatchUpCommand.hpp"

#include "LLM/LLMEngine.hpp"
#include "Discord/Utility.hpp"

#include <iostream>
#include <latch>

// ---------------------- Commands ----------------------

CatchUpCommand::CatchUpCommand(Server* server, dpp::snowflake channelId) :
	ICommand(CATCH_UP),
	m_server(server),
	m_channelId(channelId)
{

}

void CatchUpCommand::process(LLMEngine* engine)
{
	if (!m_server) {
		return;
	}

	Channel* channelPtr = nullptr;
	for (uint32_t i = 0; i < m_server->channels.size(); i++)
	{
		if (m_server->channels[i].id == m_channelId) {
			channelPtr = &m_server->channels[i];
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
	m_server->appendChannelMessages(channelPtr, results);

#ifdef _DEBUG
	std::cout << "catch up content:" << std::endl;
	for (auto msg : results)
	{
		std::cout << msg.author.global_name << ": " << msg.content << std::endl;
	}
#endif
}
