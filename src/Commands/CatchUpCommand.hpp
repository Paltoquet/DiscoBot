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

class CatchUpCommand : public ICommand
{
public:
    explicit CatchUpCommand(dpp::snowflake guildId, dpp::snowflake channelId);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
    dpp::snowflake m_channelId;
};
