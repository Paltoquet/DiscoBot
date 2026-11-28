
#include "LLMEngine.hpp"

#include <iostream>

// ---------------------- Commands ----------------------

InitServerCommand::InitServerCommand(Server* server) :
	ICommand(INIT_SERVER),
	m_server(server)
{
}

void InitServerCommand::process(LLMEngine& engine)
{
	if (!m_server) {
		return;
	}
	// Fetches the message history of every channel (blocks this thread, which is
	// fine: it's the LLM thread, not one of DPP's).
	m_server->initialize(engine.bot());
	// TODO: feed the history to the model / restore the KV cache.
}

QuestionCommand::QuestionCommand(const dpp::slashcommand_t& event, std::string prompt) :
	ICommand(QUESTION_ASKED),
	m_event(event),
	m_prompt(std::move(prompt))
{
}

void QuestionCommand::process(LLMEngine& engine)
{
	// TODO: run llama.cpp on m_prompt. Placeholder answer until the model is wired.
	// std::string answer = "(LLM not wired yet) You asked: " + m_prompt;
	// 
	// if (answer.size() > 2000) { // Discord message limit
	// 	answer.resize(1997);
	// 	answer += "...";
	// }
	// m_event.edit_original_response(dpp::message(answer));
}

// ---------------------- Constructor ----------------------

LLMEngine::LLMEngine(dpp::cluster* bot) :
	m_bot(bot)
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
	push(std::make_unique<QuestionCommand>(event, std::move(prompt)));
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
			command->process(*this);
		}
		catch (const std::exception& e) {
			std::cerr << "LLMEngine: command " << int(command->type()) << " failed: " << e.what() << "\n";
		}
	}
}
