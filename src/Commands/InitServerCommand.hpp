#pragma once

#include <dpp/dpp.h>

#include "Discord/Server.hpp"
#include "ICommand.hpp"

class LLMEngine;

class InitServerCommand : public ICommand
{
public:
    explicit InitServerCommand(const dpp::guild& server);

public:
    void process(LLMEngine* engine) override;

private:
    dpp::guild m_serverDesc;
};