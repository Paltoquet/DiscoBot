
#include "LLMEngine.hpp"

#include "Commands/InitServerCommand.hpp"
#include "Commands/CatchUpCommand.hpp"

#include <iostream>


// ---------------------- Constructor ----------------------

LLMEngine::LLMEngine(dpp::cluster* bot) :
	m_bot(bot)
{
}

LLMEngine::~LLMEngine()
{

}

// ---------------------- Methods ----------------------

void LLMEngine::initialize()
{
	// load model
}

void LLMEngine::push(std::unique_ptr<ICommand> command)
{
	{
		std::lock_guard<std::mutex> lock(m_queueLock);
		m_cmdQueue.push(std::move(command));
	}
	// Notify after unlocking so the woken thread doesn't block on the mutex again.
	m_wakeUpCv.notify_one();
}

void LLMEngine::requestInitServer(Server* server)
{
	push(std::make_unique<InitServerCommand>(server));
}

void LLMEngine::requestResponse(const dpp::slashcommand_t& event, std::string prompt)
{
	// push(std::make_unique<QuestionCommand>(event, std::move(prompt)));
}

void LLMEngine::requestCatchUp(Server* server, dpp::snowflake channel_id)
{
	push(std::make_unique<CatchUpCommand>(server, channel_id));
}

void LLMEngine::stop()
{
	std::lock_guard<std::mutex> lock(m_queueLock);
	m_running = false;
	m_wakeUpCv.notify_all();
}

void LLMEngine::run()
{
	m_running = true;

	while (m_running)
	{
		std::unique_ptr<ICommand> command;
		{
			std::unique_lock<std::mutex> lock(m_queueLock);

			// Loop re-checks condition after any wakeup, including spurious wakeups.
			while (m_cmdQueue.empty() && m_running) {
				m_wakeUpCv.wait(lock);
			}

			if (!m_running) {
				break;
			}

			command = std::move(m_cmdQueue.front());
			m_cmdQueue.pop();
		}

		try {
			command->process(this);
		}
		catch (const std::exception& e) {
			std::cerr << "LLMEngine: command " << int(command->type()) << " failed: " << e.what() << "\n";
		}
	}
}
