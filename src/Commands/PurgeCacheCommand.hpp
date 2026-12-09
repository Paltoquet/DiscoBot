#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class PurgeCacheCommand : public ICommand
{
public:
    explicit PurgeCacheCommand(const dpp::user& user, const dpp::snowflake& guildId, const dpp::snowflake& channelId);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::user m_user;
    dpp::snowflake m_guildId;
    dpp::snowflake m_channelId;
};
