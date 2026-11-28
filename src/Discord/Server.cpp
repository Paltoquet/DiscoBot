
#include "Server.hpp"
#include "Utility.hpp"

#include <memory>
#include <filesystem>
#include <latch>

std::map<dpp::snowflake, std::unique_ptr<Server>> gServers;

// Should be C:\Users\Silferinor\Projects\DiscoBot\data
#ifndef SERVER_DATA_DIR
#define SERVER_DATA_DIR "./data"
#endif

void loadCachedServer()
{

}

Server* findOrCreateServer(const dpp::guild& guild)
{
    auto serverIt = gServers.find(guild.id);
    if (serverIt == gServers.end())
    {
        std::unique_ptr<Server> server = std::make_unique<Server>(guild);
        dpp::snowflake serverId = server->id;
        gServers[serverId] = std::move(server);
        return gServers[serverId].get();
    }
    return serverIt->second.get();
}

void findAndEraseServer(dpp::snowflake serverId)
{
    // Do nothing for now, not a goal
    // gServers.erase(event.deleted.id);
    // delete all files in filesystem
}

// -------------------- Helpers --------------------
const char* channelTypeName(dpp::channel_type type) {
    switch (type) {
        case dpp::CHANNEL_TEXT: return "text";
        case dpp::CHANNEL_VOICE: return "voice";
        case dpp::CHANNEL_CATEGORY: return "category";
        case dpp::CHANNEL_ANNOUNCEMENT: return "announcement";
        case dpp::CHANNEL_STAGE: return "stage";
        case dpp::CHANNEL_FORUM: return "forum";
        case dpp::CHANNEL_MEDIA: return "media";
        default: return "other";
    }
}

const std::filesystem::path dataFolder = std::filesystem::path(SERVER_DATA_DIR);

std::filesystem::path makeChannelLogPath(const dpp::guild& guild, const dpp::channel& channel)
{
    std::filesystem::path result = dataFolder;
    result.append(guild.name);
    result.append(channel.name);
    result.replace_extension(".json");
    return result;
}

std::filesystem::path makeLLMCachePath(const dpp::guild& guild, const dpp::channel& channel)
{
    std::filesystem::path result = dataFolder;
    result.append(guild.name);
    result.append(channel.name);
    result.replace_extension(".kv");
    return result;
}

// -------------------- Server --------------------

Server::Server(const dpp::guild& guild)
{
    this->id = guild.id;
    this->name = guild.name;
    this->channels.reserve(guild.channels.size());

    // The guild only stores channel ids; the channel objects live in DPP's cache,
    // which is filled from the same GUILD_CREATE payload before the event fires.
    for (dpp::snowflake channel_id : guild.channels) {
        if (const dpp::channel* c = dpp::find_channel(channel_id)) {
            std::filesystem::path conversationPath = makeChannelLogPath(guild, *c);
            std::filesystem::path kvCachePath = makeLLMCachePath(guild, *c);
            this->channels.emplace_back(c->id, c->name, c->get_type(), c->parent_id, c->position, conversationPath.string(), kvCachePath.string());
        }
    }

    std::sort(this->channels.begin(), this->channels.end(),
        [](const Channel& a, const Channel& b) { return a.sortingPriority < b.sortingPriority; });
}

void Server::initialize(dpp::cluster& bot)
{
    // retrieve all message history
    std::latch done(channels.size());
    std::vector<std::vector<dpp::message>> results(channels.size());

    for (std::size_t i = 0; i < channels.size(); ++i) {
        auto worker = [&bot, ch = channels[i], &out = results[i], &done]() -> dpp::job {
            out = co_await fetchAllMessages(bot, ch.id);
            done.count_down();
        };
        worker();
    }

    done.wait();
}

void Server::print()
{
    std::cout << "Server \"" << this->name << "\" (id " << this->id << "), " << this->channels.size() << " channels\n";

    auto printChannel = [](const Channel& c, const char* indent) {
        std::cout << indent << "#" << c.name << " [" << channelTypeName(c.type) << "] (id " << c.id << ")\n" << std::endl;
    };

    // Channels that are not in any category come first, like in the Discord sidebar.
    for (const Channel& c : this->channels) {
        if (c.type != dpp::CHANNEL_CATEGORY && c.parentId.empty()) {
            printChannel(c, "    ");
        }
    }

    // Then each category, with its channels indented underneath.
    for (const Channel& category : this->channels) {
        if (category.type != dpp::CHANNEL_CATEGORY) {
            continue;
        }
        std::cout << "  " << category.name << " [category] (id " << category.id << ")\n";
        for (const Channel& c : this->channels) {
            if (c.parentId == category.id) {
                printChannel(c, "    ");
            }
        }
    }
    std::cout.flush();
}