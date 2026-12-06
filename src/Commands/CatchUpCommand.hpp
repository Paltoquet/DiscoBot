#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class CatchUpCommand : public ICommand
{
public:
    explicit CatchUpCommand(const dpp::snowflake& guildId, const dpp::snowflake& channelId, bool silent = false);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::snowflake m_guildId;
    dpp::snowflake m_channelId;
    bool m_silent;
};
