#pragma once

#include <dpp/dpp.h>
#include <string>
#include <vector>

#include "Discord/Server.hpp"


// ---------------------- Commands ----------------------

class ICommand
{
public:
	enum CommandType : uint8_t{
		INIT_SERVER,
		QUESTION_ASKED,
		UNKNOWN
	};

public:
	virtual void process() = 0;

private:
	CommandType m_type;
};

class InitServerCommand : public ICommand
{
public:
	InitServerCommand(Server* server);

public:
	void process() override;
};

// ---------------------- LLMEngine ----------------------

class LLMEngine
{
public:
	LLMEngine(dpp::cluster* bot);

public:
	void initialize();
	void run();

public:
	void requestInitServer(Server* server);
	void requestResponse();

private:
	dpp::cluster* m_bot;
	std::queue<std::unique_ptr<ICommand>> m_cmdQueue;
	std::mutex m_queueLock;
	std::condition_variable m_wakeUpCv;
};