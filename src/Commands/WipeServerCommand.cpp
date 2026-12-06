
#include "WipeServerCommand.hpp"

#include "LLM/LLMEngine.hpp"

#include <iostream>

extern std::mutex gServerListLock;
extern std::unordered_map<dpp::snowflake, std::unique_ptr<Server>> gServers;
extern const std::filesystem::path dataFolder;

// ---------------------- Commands ----------------------

WipeServerCommand::WipeServerCommand(const dpp::snowflake& guildId) :
    ICommand(WIPE),
    m_guildId(guildId)
{
}

void WipeServerCommand::process(LLMEngine* engine)
{
    gServerListLock.lock();
    auto serverIt = gServers.find(m_guildId);
    if (serverIt == gServers.end()) {
        gServerListLock.unlock();
        std::cerr << "Unknown server id: " << m_guildId << " in WipeServerCommand" << std::endl;
    	return;
    }

    // Wipe the whole server folder: description, channel logs and KV caches,
    const std::filesystem::path serverFolder = serverIt->second->descriptionPath.parent_path();

    // Safety net: only ever delete a direct sub folder of the data folder
    std::error_code ec;
    bool insideDataFolder = !serverFolder.empty() &&
        std::filesystem::equivalent(serverFolder.parent_path(), dataFolder, ec);

    if (insideDataFolder)
    {
        std::filesystem::remove_all(serverFolder, ec);
        if (ec)
        {
            std::cerr << "Failed to wipe " << serverFolder << ": " << ec.message() << "\n";
        }
    }
    else
    {
        std::cerr << "Refusing to wipe " << serverFolder << ": not inside " << dataFolder << "\n";
    }

    gServers.erase(serverIt);

    gServerListLock.unlock();
}
