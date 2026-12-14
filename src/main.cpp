// DiscoBot - a minimal D++ (DPP) Discord bot showcase.
//
// Set the DISCORD_TOKEN and DISCO_BOT_LLM environment variable to your bot token before running.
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
    dpp::slashcommand purge("purge", "Clear KV attention cache, history is discarded", app_id);
    dpp::slashcommand reload("reload", "Reload the full history", app_id);
    dpp::slashcommand privateMessage("pm", "Send a private message using the channel history", app_id);
    privateMessage.add_option(dpp::command_option(dpp::co_user, "user", "Who receives the private message", true));
    privateMessage.add_option(dpp::command_option(dpp::co_string, "message", "Orders, milord ?", true));
    return { ping, purge, reload, privateMessage };
}

int main() {
    // how to: https://dpp.dev/creating-a-bot-application.html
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
        else if (name == "reload") {
            const dpp::user& user = event.command.get_issuing_user();
            if (event.command.get_resolved_permission(user.id).has(dpp::p_administrator))
            {
                gLLMEngine->requestReloadServer(event.command.guild_id, event.command.channel_id);
                event.reply(dpp::message("Reloading…").set_flags(dpp::m_ephemeral));
            }
        }
        else if (name == "pm") {
            const dpp::snowflake targetId = std::get<dpp::snowflake>(event.get_parameter("user"));
            const dpp::user& target = event.command.get_resolved_user(targetId);
            const std::string message = std::get<std::string>(event.get_parameter("message"));

            // Discord refuses DMs between bots
            if (target.is_bot())
            {
                event.reply(dpp::message("I can't send private messages to bots.").set_flags(dpp::m_ephemeral));
                return;
            }
            if (gLLMEngine->isFullOfRequests())
            {
                event.reply(dpp::message("Too many requests, sorry...").set_flags(dpp::m_ephemeral));
                return;
            }

            gLLMEngine->requestPrivateMessage(event.command.guild_id, event.command.channel_id, target, message);
            // Discord expects a reply within 3 s, only the issuer sees it
            const std::string targetName = target.global_name.empty() ? target.username : target.global_name;
            event.reply(dpp::message(":ninja: target acknowledge, whispering to " + targetName + "…").set_flags(dpp::m_ephemeral));
        }
    });

    bot.on_ready([&bot](const dpp::ready_t&) {
        // Only register commands once, not on every reconnect.
        if (dpp::run_once<struct register_bot_commands>()) {
            auto commands = buildCommands(bot.me.id);
            bot.global_bulk_command_create(commands);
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
            std::lock_guard lock(gServerListLock);
            if (!gLLMEngine->isFullOfRequests())
            {
                // Discord shows it ~10 s or until the bot posts a message
                bot.channel_typing(event.msg.channel_id);
                std::string sanitizedMsg = replaceMention(event.msg.content, bot.me.id, bot.me.global_name);
                gLLMEngine->requestPrompt(event.msg.guild_id, event.msg.channel_id, sanitizedMsg);
                return;
            }
            else
            {
                event.reply("Stop spamming you dumb :duck:");
            }
        }
        // catch up command
        if (event.msg.content.find("catchup") != std::string::npos)
        {
            const dpp::user& user = event.msg.author;
            dpp::channel* c = dpp::find_channel(event.msg.channel_id);
            dpp::permission perms = c ? c->get_user_permissions(event.msg.member) : dpp::permission();
            if (perms.has(dpp::p_administrator))
            {
                gLLMEngine->requestCatchUp(event.msg.guild_id, event.msg.channel_id);
                return;
            }
        }
    });

    // DPP threads are still processing shards in the background
    // main thread become the LLM thread: run() blocks until gLLMEngine->stop() is called.
    bot.start(dpp::st_return);
    gLLMEngine->runEventLoop();

    bot.shutdown();
    gLLMEngine->exit();
    gLLMEngine.reset();
    return 0;
}
