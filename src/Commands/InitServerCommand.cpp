
#include "InitServerCommand.hpp"

#include "LLM/LLMEngine.hpp"

#include <iostream>

// ---------------------- Commands ----------------------

InitServerCommand::InitServerCommand(Server* server) :
	ICommand(INIT_SERVER),
	m_server(server)
{
}

void InitServerCommand::process(LLMEngine* engine)
{
	if (!m_server) {
		return;
	}
	// Fetches the message history of every channel
	m_server->downloadChatLogs(engine->bot());
	// save the description
	m_server->saveDescriptionToDisk();
	// reload all the channels
	m_server->loadFromDisk();
	// TODO: feed the history to the model / restore the KV cache.
}
