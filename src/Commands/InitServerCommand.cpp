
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
	// Fetches the message history of every channel (blocks this thread, which is
	// fine: it's the LLM thread, not one of DPP's).
	m_server->downloadContent(engine->bot());
	// TODO: feed the history to the model / restore the KV cache.
	m_server->loadFromDisk();
}
