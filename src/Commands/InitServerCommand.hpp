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
#include "ICommand.hpp"

class LLMEngine;

class InitServerCommand : public ICommand
{
public:
	explicit InitServerCommand(Server* server);

public:
	void process(LLMEngine* engine) override;

private:
	Server* m_server;
};