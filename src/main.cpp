// DiscoBot - a minimal D++ (DPP) Discord bot showcase.
//
// Set the DISCORD_TOKEN environment variable to your bot token before running.
// Optionally set DISCORD_GUILD_ID to register commands instantly on one server
// (global commands can take a while to show up).
// 
// Bots can be configured on:
// https://discord.com/developers/applications/
// Don't forged the content message permission

#include <dpp/dpp.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "Discord/Server.hpp"
#include "Discord/Utility.hpp"
#include "LLM/LLMEngine.hpp"

// TODO
// Sample params
// Memory per channel
// shudown command


std::unique_ptr<LLMEngine> gLLMEngine;
std::string gBotName = "@CCPBot";

extern std::mutex gServerListLock;

std::string getEnv(const char* name) {
#ifdef _WIN32
    char* value = nullptr;
    size_t len = 0;
    if (_dupenv_s(&value, &len, name) != 0 || value == nullptr) {
        return {};
    }
    std::string result(value);
    free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value ? value : "";
#endif
}

std::vector<dpp::slashcommand> buildCommands(dpp::snowflake app_id) {
    dpp::slashcommand ping("ping", "Check that the bot is alive", app_id);
    dpp::slashcommand purge("purge", "Clear KV attention cache", app_id);

    dpp::slashcommand hello("hello", "Say hello to someone", app_id);
    hello.add_option(dpp::command_option(dpp::co_user, "user", "Who to greet", false));

    return { ping, purge, hello };
}

int main() {
    // https://dpp.dev/creating-a-bot-application.html
    const std::string token = getEnv("DISCO_BOT_TOKEN");
    // "C:\PathTo\Qwen\Qwen3.8-27B-FP8\Qwen3.8-27B-Q8_0.gguf"
    const std::string modelPath = getEnv("DISCO_BOT_LLM");
    if (token.empty()) {
        std::cerr << "Please set the DISCO_BOT_TOKEN environment variable to your bot token.\n";
        return 1;
    }
    if (modelPath.empty())
    {
        std::cerr << "Please set the DISCO_BOT_LLM environment variable to your .gguf model.\n";
        return 1;
    }

    const std::string guild_id = getEnv("DISCO_GUILD_ID");

    // we need i_message_content permission to retrieve messages
    dpp::cluster bot(token, dpp::i_default_intents | dpp::i_message_content);
    bot.on_log(dpp::utility::cout_logger());

    // Start LLM engine before the bot
    gLLMEngine = std::make_unique<LLMEngine>(&bot, modelPath);
    if (!gLLMEngine->initialize())
    {
        std::cerr << "Failed initializing LLM Engine...\n";
        return 0;
    }

    // Init cached servers in data folder
    loadServersFromDisk(gLLMEngine.get());

    // Add discord callbacks
    bot.on_slashcommand([&bot](const dpp::slashcommand_t& event) {
        const std::string name = event.command.get_command_name();

        if (name == "ping") {
            event.reply("Pong! Websocket latency: " +
                        std::to_string(static_cast<int>(bot.get_shard(0)->websocket_ping * 1000)) + " ms");
        } 
        else if (name == "purge") {
            const dpp::user& user = event.command.get_issuing_user();
            if (event.command.get_resolved_permission(user.id).has(dpp::p_administrator))
            {
                gLLMEngine->requestPurgeServerCache(user, event.command.guild_id, event.command.channel_id);
            }
            event.reply(dpp::message("Purging…").set_flags(dpp::m_ephemeral));
        }
        else if (name == "hello") {
            dpp::snowflake target = event.command.get_issuing_user().id;
            const auto param = event.get_parameter("user");
            if (std::holds_alternative<dpp::snowflake>(param)) {
                target = std::get<dpp::snowflake>(param);
            }
            event.reply("Hello, " + dpp::user::get_mention(target) + "! :wave:");
        }
    });

    bot.on_ready([&bot, guild_id](const dpp::ready_t&) {
        // Only register commands once, not on every reconnect.
        if (dpp::run_once<struct register_bot_commands>()) {
            auto commands = buildCommands(bot.me.id);
            if (!guild_id.empty()) {
                bot.guild_bulk_command_create(commands, dpp::snowflake(guild_id));
            } else {
                bot.global_bulk_command_create(commands);
            }
        }
        std::cout << "Logged in as " << bot.me.format_username() << "\n";
    });

    // Fired on connect to server
    bot.on_guild_create([](const dpp::guild_create_t& event) {
        std::lock_guard lock(gServerListLock);
        if (event.created.is_unavailable()) 
            return;

        Server* candidateServer = findServer(event.created.id);
        if (candidateServer)
        {
            Server freshServer = Server(event.created);
            if (*candidateServer == freshServer)
            // if (false)
            {
                // Found existing cached server, nothing to be done
                return;
            }
            else
            {
                gLLMEngine->requestWipeServer(event.created.id);
            }
        }
        // If new server, request creation
        gLLMEngine->requestInitServer(event.created);
    });

    bot.on_guild_delete([](const dpp::guild_delete_t& event) {
        if (!event.deleted.is_unavailable())
        {
            gLLMEngine->requestWipeServer(event.deleted.id);
        }
    });

    bot.on_message_create([&](const dpp::message_create_t& event) {
        // Ignore bots, including ourselves: avoid recursion
        if (event.msg.author.is_bot())
        {
            return;
        }
        // prompt command
        const bool botTagged = std::ranges::any_of(event.msg.mentions,
            [&](const auto& mention) { return mention.first.id == bot.me.id; });
        if (botTagged)
        {
            std::string sanitizedMsg = replaceMention(event.msg.content, bot.me.id, gBotName);
            gLLMEngine->requestPrompt(event.msg.guild_id, event.msg.channel_id, sanitizedMsg);
            return;
        }
        // catch up command
        if (event.msg.content.find("catchup") != std::string::npos)
        {
            gLLMEngine->requestCatchUp(event.msg.guild_id, event.msg.channel_id);
            return;
        }
    });

    // Connect in the background (DPP threads), then use the main thread as the
    // LLM thread: run() blocks until gLLMEngine->stop() is called.
    bot.start(dpp::st_return);
    gLLMEngine->runEventLoop();

    bot.shutdown();
    gLLMEngine->exit();
    gLLMEngine.reset();
    return 0;
}
