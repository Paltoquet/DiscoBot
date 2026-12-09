
#include "Server.hpp"
#include "Utility.hpp"
#include "LLM/LLMEngine.hpp"

#include <memory>
#include <filesystem>
#include <latch>
#include <fstream>
#include <format>
#include <chrono>
#include <iostream>
#include <unordered_map>

#include <json.hpp>

std::mutex gServerListLock;
std::unordered_map<dpp::snowflake, std::unique_ptr<Server>> gServers;

// Should be C:\Users\Silferinor\Projects\DiscoBot\data
#ifndef SERVER_DATA_DIR
#define SERVER_DATA_DIR "./data"
#endif

extern const std::filesystem::path dataFolder = std::filesystem::path(SERVER_DATA_DIR);

// ---------------------- Utilities ----------------------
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

dpp::channel_type channelTypeFromName(const std::string& name) {
    if (name == "voice") return dpp::CHANNEL_VOICE;
    if (name == "category") return dpp::CHANNEL_CATEGORY;
    if (name == "announcement") return dpp::CHANNEL_ANNOUNCEMENT;
    if (name == "stage") return dpp::CHANNEL_STAGE;
    if (name == "forum") return dpp::CHANNEL_FORUM;
    if (name == "media") return dpp::CHANNEL_MEDIA;
    return dpp::CHANNEL_TEXT;
}

// Channel logs are JSON Lines: one message object per line, oldest first.
// {"timeStamp":int64,"dateUTC":"...","author":"...","content":"..."}
static nlohmann::ordered_json messageToJson(const dpp::message& msg)
{
    auto utc_sec = std::chrono::floor<std::chrono::seconds>(
        std::chrono::system_clock::from_time_t(msg.sent));

    nlohmann::ordered_json entry;
    entry["timeStamp"] = static_cast<int64_t>(msg.sent);
    entry["dateUTC"] = std::format("{:%Y-%m-%d %H:%M:%S}", utc_sec);
    // global_name is empty for users that never set a display name
    entry["author"] = msg.author.global_name.empty() ? msg.author.username : msg.author.global_name;
    entry["content"] = msg.content;
    return entry;
}

static nlohmann::ordered_json channelToJson(const Channel& channel)
{
    nlohmann::ordered_json entry;
    entry["id"] = static_cast<int64_t>(channel.id);
    entry["name"] = channel.name;
    entry["type"] = channelTypeName(channel.type);
    entry["parentId"] = static_cast<int64_t>(channel.parentId);
    return entry;
}

static nlohmann::ordered_json serverToJson(const Server& server)
{
    nlohmann::ordered_json entry;
    entry["id"] = static_cast<int64_t>(server.id);
    entry["name"] = server.name;

    nlohmann::ordered_json channels = nlohmann::ordered_json::array();
    for (const Channel& channel : server.channels)
    {
        channels.push_back(channelToJson(channel));
    }
    entry["channels"] = std::move(channels);
    return entry;
}

static void writeMessageLines(std::ofstream& out, const std::vector<dpp::message>& messages)
{
    for (const dpp::message& msg : messages)
    {
        // use -1 to disables pretty-printing and newlines
        // replace invalid UTF-8 instead of throwing
        out << messageToJson(msg).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
    }
}

// ---------------------- Servers lookup ----------------------
void loadServersFromDisk(LLMEngine* engine)
{
    // Layout: data/<server name>/<server name>.json (see makeServerDescriptionPath)
    std::error_code dirEc;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(dataFolder, dirEc))
    {
        std::error_code ec;
        if (!entry.is_directory(ec))
        {
            continue;
        }

        std::filesystem::path descriptionPath = entry.path() / entry.path().filename();
        descriptionPath += ".json";
        if (!std::filesystem::exists(descriptionPath, ec))
        {
            continue;
        }

        std::unique_ptr<Server> server = std::make_unique<Server>(descriptionPath);
        dpp::snowflake serverId = server->id;
        gServers[serverId] = std::move(server);

        engine->registerLLMServer(gServers[serverId].get());
    }

    if (dirEc)
    {
        std::cerr << "Failed to read " << dataFolder << ": " << dirEc.message() << "\n";
    }
}

Server* createServer(const dpp::guild& guild)
{
    assert(gServers.find(guild.id) == gServers.end());
    std::unique_ptr<Server> server = std::make_unique<Server>(guild);
    dpp::snowflake serverId = server->id;
    gServers[serverId] = std::move(server);
    return gServers[serverId].get();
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

// ---------------------- Helpers ----------------------
// Discord names are UTF-8. On Windows, building a path from a std::string
// uses the ANSI code page, which mangles accents ("général" -> "gÃ©nÃ©ral").
std::filesystem::path utf8Path(const std::string& s)
{
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

std::filesystem::path makeServerDescriptionPath(const dpp::guild& guild)
{
    return dataFolder / utf8Path(guild.name) / utf8Path(guild.name + ".json");
}

std::filesystem::path makeChannelLogPath(const std::string& serverName, const std::string& channelName)
{
    return dataFolder / utf8Path(serverName) / "channel" / utf8Path(channelName + ".jsonl");
}

std::filesystem::path makeLLMCachePath(const std::string& serverName, const std::string& channelName)
{
    return dataFolder / utf8Path(serverName) / "channel" / utf8Path(channelName + ".kv");
}

std::filesystem::path makeMemoryPath(const std::string& serverName, const std::string& channelName)
{
    return dataFolder / utf8Path(serverName) / "channel" / utf8Path(channelName + ".md");
}

// ---------------------- Server ----------------------
Server::Server(const dpp::guild& guild):
    m_llmContext(nullptr),
    m_activeKVChannel(nullptr),
    m_llmCacheDirty(false)
{
    this->id = guild.id;
    this->name = guild.name;
    this->channels.reserve(guild.channels.size());
    this->descriptionPath = makeServerDescriptionPath(guild);

    for (dpp::snowflake channel_id : guild.channels) {
        if (const dpp::channel* c = dpp::find_channel(channel_id)) {
            std::filesystem::path conversationPath = makeChannelLogPath(guild.name, c->name);
            std::filesystem::path kvCachePath = makeLLMCachePath(guild.name, c->name);
            std::filesystem::path memoryPath = makeMemoryPath(guild.name, c->name);
            this->channels.emplace_back(c->id, c->name, c->get_type(), c->parent_id, c->position, conversationPath, kvCachePath, memoryPath);
        }
    }

    std::sort(this->channels.begin(), this->channels.end(),
        [](const Channel& a, const Channel& b) { return a.sortingPriority < b.sortingPriority; });
}

Server::Server(const std::filesystem::path& disc)
{
    this->descriptionPath = disc;
    loadFromDisk();
}

bool Server::operator==(const Server& other) const
{
    if (id != other.id || name != other.name || channels.size() != other.channels.size())
    {
        return false;
    }

    for (const Channel& current : channels)
    {
        bool foundChannel = false;
        for (const Channel& other : other.channels)
        {
            if (current == other)
            {
                foundChannel = true;
                break;
            }
        }

        if (!foundChannel)
        {
            return false;
        }
    }
    return true;
}

// ---------------------- Public methods ----------------------

void Server::saveDescriptionToDisk()
{
    std::error_code ec;
    std::filesystem::create_directories(descriptionPath.parent_path(), ec);
    if (ec)
    {
        std::cerr << "Failed to create directory " << descriptionPath.parent_path() << ": " << ec.message() << "\n";
        return;
    }

    std::ofstream out(descriptionPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        std::cerr << "Failed to open " << descriptionPath << " for writing\n";
        return;
    }

    // serialize
    nlohmann::ordered_json entry = serverToJson(*this);
    out << entry.dump(4, '    ', false, nlohmann::json::error_handler_t::replace);
}

void Server::loadFromDisk()
{
    loadServerDescriptionFromDisk();

    for (uint32_t i = 0; i < this->channels.size(); i++)
    {
        Channel* currentChannel = &this->channels[i];
        if (currentChannel->type != dpp::CHANNEL_CATEGORY)
        {
            loadChannelFromDisk(currentChannel);
        }
    }
}

void Server::downloadChatLogs(dpp::cluster* bot)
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
                // could reuse the latch here
                downloadChannelHistory(bot, currentChannel);
            }
        }
    }
}

void Server::appendChannelMessages(Channel* channel, const std::vector<dpp::message>& messages)
{
    if (messages.empty())
    {
        return;
    }

    std::ofstream out(channel->discussionPath, std::ios::binary | std::ios::app);
    if (!out)
    {
        std::cerr << "Failed to open " << channel->discussionPath << " for writing\n";
        return;
    }

    // messages should come oldest first,
    writeMessageLines(out, messages);

    channel->lastMessageSent = messages.back().sent;
}

void Server::purgeChannelMessages(Channel* channel)
{
    // trunc empty the file
    std::ofstream out(channel->discussionPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        std::cerr << "Failed to open " << channel->discussionPath << " for purging\n";
        return;
    }

    channel->lastMessageSent = 0;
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

    // Remove all discord side thinking:
    removeThinkingFromDiscordMessages(results);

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
    writeMessageLines(out, results);
}

void Server::loadServerDescriptionFromDisk()
{
    std::ifstream in(descriptionPath, std::ios::binary);
    if (!in)
    {
        std::cerr << "Failed to open " << descriptionPath << " for reading\n";
        return;
    }

    // allow_exceptions = false: a corrupted file gives a "discarded" value instead of throwing
    nlohmann::json description = nlohmann::json::parse(in, nullptr, false);
    if (description.is_discarded())
    {
        std::cerr << "Failed to parse " << descriptionPath << "\n";
        return;
    }

    // Written by serverToJson: { "id", "name", "channels": [ { "id", "name", "type", "parentId" } ] }
    this->id = static_cast<uint64_t>(description.value("id", int64_t(0)));
    this->name = description.value("name", std::string());

    this->channels.clear();
    auto channelsIt = description.find("channels");
    if (channelsIt == description.end() || !channelsIt->is_array())
    {
        return;
    }

    this->channels.reserve(channelsIt->size());
    for (const nlohmann::json& c : *channelsIt)
    {
        dpp::snowflake channelId = static_cast<uint64_t>(c.value("id", int64_t(0)));
        std::string channelName = c.value("name", std::string());
        dpp::channel_type type = channelTypeFromName(c.value("type", std::string()));
        dpp::snowflake parentId = static_cast<uint64_t>(c.value("parentId", int64_t(0)));

        // The file is written in the already sorted order, so the index keeps that order on reload.
        uint16_t sortingPriority = static_cast<uint16_t>(this->channels.size());

        this->channels.emplace_back(channelId, channelName, type, parentId, sortingPriority,
            makeChannelLogPath(this->name, channelName), makeLLMCachePath(this->name, channelName), makeMemoryPath(this->name, channelName));
    }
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

    // Read the last line only: walk back from the end, skipping the trailing newline.
    in.seekg(0, std::ios::end);
    std::streamoff pos = in.tellg();
    while (pos > 0)
    {
        in.seekg(pos - 1);
        int c = in.peek();
        if (c != '\n' && c != '\r')
        {
            break;
        }
        pos--;
    }
    const std::streamoff lineEnd = pos;
    while (pos > 0)
    {
        in.seekg(pos - 1);
        if (in.peek() == '\n')
        {
            break;
        }
        pos--;
    }

    if (lineEnd == pos)
    {
        return; // empty file
    }

    std::string lastLine(static_cast<size_t>(lineEnd - pos), '\0');
    in.seekg(pos);
    in.read(lastLine.data(), lastLine.size());

    // allow_exceptions = false: a corrupted line gives a "discarded" value instead of throwing
    nlohmann::json lastMsg = nlohmann::json::parse(lastLine, nullptr, false);
    if (lastMsg.is_discarded())
    {
        std::cerr << "Failed to parse last line of " << channel->discussionPath << "\n";
        return;
    }

    // Messages are written oldest first, so the newest is the last line.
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