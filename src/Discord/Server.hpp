#pragma once

#include <dpp/dpp.h>
#include <filesystem>
#include <string>
#include <vector>

#include "llama.h"

class Server;
class LLMEngine;

void loadServersFromDisk(LLMEngine* engine);
Server* createServer(const dpp::guild& guild);
Server* findServer(const dpp::snowflake guildId);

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
    std::filesystem::path memoryPath;

    // Message processing
    time_t lastMessageSent = 0;
    uint32_t cacheResetCounter = 0;

    // Compares what the server description stores (see channelToJson).
    // sortingPriority is skipped: Discord's position on one side, the saved index on the other.
    bool operator==(const Channel& other) const
    {
        return id == other.id && name == other.name && type == other.type && parentId == other.parentId;
    }
};

class Server {

public:
    Server(const dpp::guild& guild);
    Server(const std::filesystem::path& disc);

    // Same id, name and set of channels, whatever their order (C++20 generates operator!=)
    bool operator==(const Server& other) const;

public:
    void downloadChatLogs(dpp::cluster* bot);
    void saveDescriptionToDisk();
    void loadFromDisk();
    void appendChannelMessages(Channel* channel, const std::vector<dpp::message>& messages);
    void purgeChannelMessages(Channel* channel);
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

    // LLM model
    llama_context* m_llmContext;
    // stores which channel currently fill the KV cache, can be null
    Channel* m_activeKVChannel;
    // current loaded tokens for the active channel
    std::vector<llama_token> m_llmTokens;
    // True when the context holds tokens that the channel's .kv cache file doesn't have yet
    bool m_llmCacheDirty = false;
};