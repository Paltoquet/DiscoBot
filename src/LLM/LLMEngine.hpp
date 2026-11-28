#pragma once

#include <dpp/dpp.h>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

#include "Discord/Server.hpp"

class LLMEngine;

// ---------------------- Commands ----------------------
// Work items queued by the Discord callbacks (DPP thread pool) and executed one
// at a time on the LLM thread, we leave DPP shard alone

class ICommand
{
public:
	enum CommandType : uint8_t {
		INIT_SERVER,
		QUESTION_ASKED,
		UNKNOWN
	};

public:
	explicit ICommand(CommandType type) : m_type(type) {}
	virtual ~ICommand() = default;

	virtual void process(LLMEngine& engine) = 0;
	CommandType type() const { return m_type; }

private:
	CommandType m_type;
};

class InitServerCommand : public ICommand
{
public:
	explicit InitServerCommand(Server* server);

public:
	void process(LLMEngine& engine) override;

private:
	Server* m_server;
};

class QuestionCommand : public ICommand
{
public:
	// The event is copied: it must outlive the DPP callback that created it.
	QuestionCommand(const dpp::slashcommand_t& event, std::string prompt);

public:
	void process(LLMEngine& engine) override;

private:
	dpp::slashcommand_t m_event;
	std::string m_prompt;
};

// ---------------------- LLMEngine ----------------------

class LLMEngine
{
public:
	explicit LLMEngine(dpp::cluster* bot);

public:
	void initialize();
	// Blocks the calling thread, processing queued commands until stop() is called.
	void run();
	// Thread safe; run() returns once the command currently processed is done.
	void stop();

public:
	// Thread safe, can be called from any DPP callback.
	void requestInitServer(Server* server);
	void requestResponse(const dpp::slashcommand_t& event, std::string prompt);

public:
	dpp::cluster* bot() { return m_bot; }

private:
	void push(std::unique_ptr<ICommand> command);

private:
	dpp::cluster* m_bot;
	std::queue<std::unique_ptr<ICommand>> m_cmdQueue;
	std::mutex m_queueLock;
	std::condition_variable m_wakeUpCv;
	std::atomic<bool> m_running{ false };
};
