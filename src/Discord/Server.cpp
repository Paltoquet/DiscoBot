
#include "Server.hpp"
#include "Utility.hpp"

#include <memory>
#include <filesystem>
#include <latch>
#include <fstream>
#include <format>
#include <chrono>
#include <iostream>

#include <json.hpp>

std::map<dpp::snowflake, std::unique_ptr<Server>> gServers;

// Should be C:\Users\Silferinor\Projects\DiscoBot\data
#ifndef SERVER_DATA_DIR
#define SERVER_DATA_DIR "./data"
#endif

// ---------------------- Utilities ----------------------
// One entry of the channel log "msgs" array
static nlohmann::json messageToJson(const dpp::message& msg)
{
    auto utc_sec = std::chrono::floor<std::chrono::seconds>(
        std::chrono::system_clock::from_time_t(msg.sent));

    nlohmann::json entry;
    entry["timeStamp"] = static_cast<int64_t>(msg.sent);
    entry["dateUTC"] = std::format("{:%Y-%m-%d %H:%M:%S}", utc_sec);
    // global_name is empty for users that never set a display name
    entry["author"] = msg.author.global_name.empty() ? msg.author.username : msg.author.global_name;
    entry["content"] = msg.content;
    return entry;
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

Server* findServer(const dpp::snowflake guildId)
{
    auto serverIt = gServers.find(guildId);
    if (serverIt == gServers.end())
    {
        return nullptr;
    }
    return serverIt->second.get();
}

void findAndEraseServer(dpp::snowflake serverId)
{
    // Do nothing for now, not a goal
    // gServers.erase(event.deleted.id);
    // delete all files in filesystem
}

// ---------------------- Helpers ----------------------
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

// Discord names are UTF-8. On Windows, building a path from a std::string
// uses the ANSI code page, which mangles accents ("général" -> "gÃ©nÃ©ral").
std::filesystem::path utf8Path(const std::string& s)
{
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

std::filesystem::path makeChannelLogPath(const dpp::guild& guild, const dpp::channel& channel)
{
    return dataFolder / utf8Path(guild.name) / utf8Path(channel.name + ".json");
}

std::filesystem::path makeLLMCachePath(const dpp::guild& guild, const dpp::channel& channel)
{
    return dataFolder / utf8Path(guild.name) / utf8Path(channel.name + ".kv");
}

// ---------------------- Server ----------------------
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
            this->channels.emplace_back(c->id, c->name, c->get_type(), c->parent_id, c->position, conversationPath, kvCachePath);
        }
    }

    std::sort(this->channels.begin(), this->channels.end(),
        [](const Channel& a, const Channel& b) { return a.sortingPriority < b.sortingPriority; });
}

// ---------------------- Public methods ----------------------
void Server::downloadContent(dpp::cluster* bot)
{
    for (uint32_t i = 0; i < this->channels.size(); i++)
    {
        Channel* currentChannel = &this->channels[i];
        // check if history exists first
        std::error_code ec;
        bool isCategory = currentChannel->type == dpp::CHANNEL_CATEGORY;
        bool historyPresent = std::filesystem::exists(currentChannel->discussionPath, ec);

        if (!isCategory)
        {
            if (ec || !historyPresent)
            {
                // could use the latch here
                downloadChannelHistory(bot, currentChannel);
            }
        }
    }
}

void Server::loadFromDisk()
{
    for (uint32_t i = 0; i < this->channels.size(); i++)
    {
        Channel* currentChannel = &this->channels[i];
        if (currentChannel->type != dpp::CHANNEL_CATEGORY)
        {
            loadChannelFromDisk(currentChannel);
        }
    }
}

void Server::appendChannelMessages(Channel* channel, const std::vector<dpp::message>& messages)
{
    if (messages.empty())
    {
        return;
    }

    std::ifstream in(channel->discussionPath, std::ios::binary);
    if (!in)
    {
        std::cerr << "Failed to open " << channel->discussionPath << " for reading\n";
        return;
    }

    nlohmann::json msgHistory = nlohmann::json::parse(in, nullptr, false);
    in.close();
    if (msgHistory.is_discarded())
    {
        std::cerr << "Failed to parse " << channel->discussionPath << "\n";
        return;
    }

    nlohmann::json& msgs = msgHistory["msgs"];
    if (!msgs.is_array())
    {
        msgs = nlohmann::json::array();
    }

    // messages come from fetchAllMessagesSince(lastMessageSent + 1), sorted oldest first,
    // so they are all newer than the file content: the right place is the end.
    for (const dpp::message& msg : messages)
    {
        msgs.push_back(messageToJson(msg));
    }

    std::ofstream out(channel->discussionPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        std::cerr << "Failed to open " << channel->discussionPath << " for writing\n";
        return;
    }
    out << msgHistory.dump(4, ' ', false, nlohmann::json::error_handler_t::replace);

    channel->lastMessageSent = messages.back().sent;
}

// ---------------------- Private Methods ----------------------
void Server::downloadChannelHistory(dpp::cluster* bot, Channel* channel)
{
    // std::latch done(channels.size());
    std::latch done(1);
    std::vector<dpp::message> results;

    auto fetch = [](dpp::cluster* bot, dpp::snowflake channelId,
        std::vector<dpp::message>* out, std::latch* done) -> dpp::job {
            try {
                *out = co_await fetchAllMessages(*bot, channelId);
            }
            catch (const std::exception& e) {
                std::cerr << "Failed to fetch history of channel " << channelId << ": " << e.what() << "\n";
            }
            done->count_down();
        };

    fetch(bot, channel->id, &results, &done);

    done.wait();

    // Save to file:
    // {
    //     "Channel": "ChannelName",
    //     "msgs": [ { "timeStamp": int64, "dateUTC": "...", "author": "...", "content": "..." }, ... ]
    // }
    nlohmann::json msgHistory;
    msgHistory["Channel"] = channel->name;
    nlohmann::ordered_json msgs = nlohmann::json::array();

    for (const dpp::message& msg : results)
    {
        msgs.push_back(messageToJson(msg));
    }
    msgHistory["msgs"] = std::move(msgs);

    const std::filesystem::path& outPath = channel->discussionPath;
    std::error_code ec;
    std::filesystem::create_directories(outPath.parent_path(), ec);
    if (ec)
    {
        std::cerr << "Failed to create directory " << outPath.parent_path() << ": " << ec.message() << "\n";
        return;
    }

    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        std::cerr << "Failed to open " << outPath << " for writing\n";
        return;
    }
    // replace invalid UTF-8 instead of throwing
    out << msgHistory.dump(4, ' ', false, nlohmann::json::error_handler_t::replace);
}

void Server::loadChannelFromDisk(Channel* channel)
{
    channel->lastMessageSent = 0;

    std::ifstream in(channel->discussionPath, std::ios::binary);
    if (!in)
    {
        std::cerr << "Failed to open " << channel->discussionPath << " for reading\n";
        return;
    }

    // allow_exceptions = false: a corrupted file gives a "discarded" value instead of throwing
    nlohmann::json msgHistory = nlohmann::json::parse(in, nullptr, false);
    if (msgHistory.is_discarded())
    {
        std::cerr << "Failed to parse " << channel->discussionPath << "\n";
        return;
    }

    auto msgsIt = msgHistory.find("msgs");
    if (msgsIt == msgHistory.end() || !msgsIt->is_array())
    {
        return;
    }

    if (msgsIt->empty())
    {
        return;
    }

    // Messages are written oldest first, so the newest is the last one.
    const nlohmann::json& lastMsg = msgsIt->back();
    auto tsIt = lastMsg.find("timeStamp");
    if (tsIt != lastMsg.end() && tsIt->is_number_integer())
    {
        channel->lastMessageSent = static_cast<time_t>(tsIt->get<int64_t>());
    }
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