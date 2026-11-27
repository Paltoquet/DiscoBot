
#include "Server.hpp"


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

// -------------------- Server --------------------
Server makeServer(const dpp::guild& guild) {
    Server server = {};
    server.id = guild.id;
    server.name = guild.name;
    server.channels.reserve(guild.channels.size());

    // The guild only stores channel ids; the channel objects live in DPP's cache,
    // which is filled from the same GUILD_CREATE payload before the event fires.
    for (dpp::snowflake channel_id : guild.channels) {
        if (const dpp::channel* c = dpp::find_channel(channel_id)) {
            server.channels.push_back({c->id, c->name, c->get_type(), c->parent_id, c->position});
        }
    }

    std::sort(server.channels.begin(), server.channels.end(),
              [](const Channel& a, const Channel& b) { return a.sorting_priority < b.sorting_priority; });
    return server;
}

void printServer(const Server& server) {
    std::cout << "Server \"" << server.name << "\" (id " << server.id << "), " << server.channels.size() << " channels\n";

    auto printChannel = [](const Channel& c, const char* indent) {
        std::cout << indent << "#" << c.name << " [" << channelTypeName(c.type) << "] (id " << c.id << ")\n" << std::endl;
    };

    // Channels that are not in any category come first, like in the Discord sidebar.
    for (const Channel& c : server.channels) {
        if (c.type != dpp::CHANNEL_CATEGORY && c.parentId.empty()) {
            printChannel(c, "    ");
        }
    }

    // Then each category, with its channels indented underneath.
    for (const Channel& category : server.channels) {
        if (category.type != dpp::CHANNEL_CATEGORY) {
            continue;
        }
        std::cout << "  " << category.name << " [category] (id " << category.id << ")\n";
        for (const Channel& c : server.channels) {
            if (c.parentId == category.id) {
                printChannel(c, "    ");
            }
        }
    }
    std::cout.flush();
}