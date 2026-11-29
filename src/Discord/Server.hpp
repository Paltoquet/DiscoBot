#pragma once

#include <dpp/dpp.h>
#include <filesystem>
#include <string>
#include <vector>

class Server;

Server* findOrCreateServer(const dpp::guild& guild);
Server* findServer(const dpp::snowflake guildId);
void findAndEraseServer(dpp::snowflake serverId);

struct Channel {
    dpp::snowflake id;
    std::string name;
    dpp::channel_type type = dpp::CHANNEL_TEXT;
    // CHANNEL_CATEGORY, Salons vocaux, Salons textuels, 0 if none
    dpp::snowflake parentId;
    uint16_t sortingPriority = 0;

    // LLM cache and logs
    std::filesystem::path discussionPath;
    std::filesystem::path kvCachePath;

    // Message processing
    time_t lastMessageSent = 0;
};

class Server {

public:
    Server(const dpp::guild& guild);
    Server(const std::filesystem::path& disc);

public:
    void downloadChatLogs(dpp::cluster* bot);
    void saveDescriptionToDisk();
    void loadFromDisk();
    void appendChannelMessages(Channel* channel, const std::vector<dpp::message>& messages);
    void print();

private:
    void downloadChannelHistory(dpp::cluster* bot, Channel* channel);
    void loadServerDescriptionFromDisk();
    void loadChannelFromDisk(Channel* channel);

public:
    dpp::snowflake id;
    std::string name;
    std::vector<Channel> channels;

    // serialized description, used to check for new channels
    std::filesystem::path descriptionPath;
};