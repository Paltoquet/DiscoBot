
#include "LLMEngine.hpp"

// ---------------------- Constructor ----------------------

LLMEngine::LLMEngine(dpp::cluster* bot):
	m_bot(bot)
{

}

// ---------------------- Methods ----------------------

void LLMEngine::initialize()
{
	// load model
}

void LLMEngine::requestInitServer(Server* server)
{
	m_queueLock.lock();
	m_cmdQueue.emplace(std::make_unique<InitServerCommand>(server));
	m_wakeUpCv.notify_one();
}

void LLMEngine::requestResponse()
{

}

void LLMEngine::run()
{
	while()
}