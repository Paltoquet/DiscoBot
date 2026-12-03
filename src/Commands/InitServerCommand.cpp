
#include "InitServerCommand.hpp"

#include "LLM/LLMEngine.hpp"

#include <iostream>

extern std::mutex gServerListLock;

// ---------------------- Commands ----------------------

InitServerCommand::InitServerCommand(const dpp::guild& server) :
    ICommand(INIT_SERVER),
    m_serverDesc(server)
{
}

void InitServerCommand::process(LLMEngine* engine)
{
    gServerListLock.lock();

    // safety check if 2 InitServerCommand have been added at the same time
    Server* candidateServer = findServer(m_serverDesc.id);
    Server* createdServer = nullptr;
    if (candidateServer)
    {
        gServerListLock.unlock();
        return;
    }
    else
    {
        createdServer = createServer(m_serverDesc);
    }
    gServerListLock.unlock();

    if (createdServer)
    {
        createdServer->print();
    }
    else
    {
        std::cerr << "Failed to create server " << m_serverDesc.name << "\n";
        return;
    }

    // Fetches the message history of every channel
    createdServer->downloadChatLogs(engine->bot());
    // save the description
    createdServer->saveDescriptionToDisk();
    // reload all the channels
    createdServer->loadFromDisk();

    // TODO: feed the history to the model / restore the KV cache.
    engine->registerLLMServer(createdServer);
}
