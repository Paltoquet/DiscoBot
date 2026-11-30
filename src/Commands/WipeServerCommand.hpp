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

class WipeServerCommand : public ICommand
{
public:
    explicit WipeServerCommand(dpp::snowflake guildId);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
};