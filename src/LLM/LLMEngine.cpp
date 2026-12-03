
#include "LLMEngine.hpp"

#include "llama.h"

#include "Commands/InitServerCommand.hpp"
#include "Commands/CatchUpCommand.hpp"
#include "Commands/WipeServerCommand.hpp"

#include <iostream>


// ---------------------- Constructor ----------------------

LLMEngine::LLMEngine(dpp::cluster* bot, std::filesystem::path llmPath) :
    m_bot(bot),
    m_llmPath(llmPath)
{
}

LLMEngine::~LLMEngine()
{

}

// ---------------------- Methods ----------------------

bool LLMEngine::initialize()
{
    // 1. Initialize the llama backend
    llama_backend_init();

    // 2. Load the GGUF model
    llama_model_params model_params = llama_model_default_params();
    model_params.n_gpu_layers = 99; // Offload layers to GPU if available; 0 for CPU-only

    // TODO add all the parameters for speedup

    m_model = llama_model_load_from_file(m_llmPath.string().c_str(), model_params);
    if (!m_model) {
        std::cerr << "Error: failed to load model from " << m_llmPath << std::endl;
        llama_backend_free();
        return false;
    }

    // Vocab is responsible to convert token to readable text
    m_vocab = llama_model_get_vocab(m_model);

    // pick the next token from the score the model outputed
    m_sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_sampler_chain_add(m_sampler, llama_sampler_init_temp(0.7f));
    llama_sampler_chain_add(m_sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

    return true;
}

void LLMEngine::registerLLMServer(Server* server)
{
    const uint32_t contextWindow = 32768;
    llama_context_params ctx_params = llama_context_default_params();
    // context window size, maximum number of tokens the context can hold at once
    // n_ctx     KV per server   Messages, roughly      Full re - read at ~300 tok / s
    // 32k         ~2.1 GiB           700–1,500                  ~2 min
    ctx_params.n_ctx = contextWindow;
    // maximum number of token you want to decode at a time
    ctx_params.n_batch = 2048;
    // tokens the GPU actually processes per step
    ctx_params.n_ubatch = 512;
    // one conversation per context
    ctx_params.n_seq_max = 1;

    // other solution would be to use a single context for all servers and use llama_state_seq_set_data with offet to the server cache data
    // see n_seq_max and llama_seq_id
    server->m_llmContext = llama_init_from_model(m_model, ctx_params);

    // load kv cache if existing
    std::vector<llama_token> cached(contextWindow);
    size_t nCached = 0;
    for (uint32_t i = 0; i < server->channels.size(); i++)
    {
        std::vector<llama_token> cached(contextWindow);
        // Should it be two separate call one for the size the other for the final load
        // also check if the file exist
        llama_state_seq_load_file(server->m_llmContext, server->descriptionPath, seqId, cached.data(), cached.size(), &nCached);
    }
}

void LLMEngine::exit()
{
    // llama_sampler_free(smpl);
    // llama_free(ctx);

    llama_sampler_free(m_sampler);
    llama_model_free(m_model);
    llama_backend_free();
}

void LLMEngine::push(std::unique_ptr<ICommand> command)
{
    {
        std::lock_guard<std::mutex> lock(m_queueLock);
        m_cmdQueue.push(std::move(command));
    }
    // Notify after unlocking so the woken thread doesn't block on the mutex again.
    m_wakeUpCv.notify_one();
}

void LLMEngine::requestInitServer(const dpp::guild& server)
{
    push(std::make_unique<InitServerCommand>(server));
}

void LLMEngine::requestResponse(const dpp::slashcommand_t& event, std::string prompt)
{
    // push(std::make_unique<QuestionCommand>(event, std::move(prompt)));
}

void LLMEngine::requestCatchUp(dpp::snowflake guildId, dpp::snowflake channelId)
{
    push(std::make_unique<CatchUpCommand>(guildId, channelId));
}

void LLMEngine::requestWipeServer(dpp::snowflake guildId)
{
    push(std::make_unique<WipeServerCommand>(guildId));
}

void LLMEngine::stopEventLoop()
{
    std::lock_guard<std::mutex> lock(m_queueLock);
    m_running = false;
    m_wakeUpCv.notify_all();
}

void LLMEngine::runEventLoop()
{
    m_running = true;

    while (m_running)
    {
        std::unique_ptr<ICommand> command;
        {
            std::unique_lock<std::mutex> lock(m_queueLock);

            // Loop re-checks condition after any wakeup, including spurious wakeups.
            while (m_cmdQueue.empty() && m_running) {
                m_wakeUpCv.wait(lock);
            }

            if (!m_running) {
                break;
            }

            command = std::move(m_cmdQueue.front());
            m_cmdQueue.pop();
        }

        try {
            command->process(this);
        }
        catch (const std::exception& e) {
            std::cerr << "LLMEngine: command " << int(command->type()) << " failed: " << e.what() << "\n";
        }
    }
}
