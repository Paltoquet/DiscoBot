#pragma once

#include <dpp/dpp.h>
#include <string>
#include <vector>

class Server;

void loadCachedServer();
Server* findOrCreateServer(const dpp::guild& guild);
void findAndEraseServer(dpp::snowflake serverId);

struct Channel {
    dpp::snowflake id;
    std::string name;
    dpp::channel_type type = dpp::CHANNEL_TEXT;
    // CHANNEL_CATEGORY, Salons vocaux, Salons textuels, 0 if none
    dpp::snowflake parentId;
    uint16_t sortingPriority = 0;

    // LLM cache and logs
    std::string discussionPath;
    std::string kvCachePath;
};

class Server {

public:
    Server(const dpp::guild& guild);

public:
    void initialize(dpp::cluster* bot);
    void print();

public:
    dpp::snowflake id;
    std::string name;
    std::vector<Channel> channels;
};