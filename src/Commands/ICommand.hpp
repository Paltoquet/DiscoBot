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
        CATCH_UP,
        PROMPT,
        PURGE,
        WIPE,
        RELOAD,
        PRIVATE_DM,
        UNKNOWN
    };

public:
    explicit ICommand(CommandType type) : m_type(type) {}
    virtual ~ICommand() = default;

    virtual void process(LLMEngine* engine) = 0;
    CommandType type() const { return m_type; }

private:
    CommandType m_type;
};