#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct llama_model;
struct llama_context;
struct llama_batch_ext;

namespace gk {

struct EngineParams {
    std::string modelPath;
    int nGpuLayers = -1;   // -1 = offload everything that fits / all layers
    int nCtx = 2048;
    int nThreads = 0;      // 0 = auto (half of logical cores, min 2)
};

struct ChatMessage {
    std::string role;      // "system", "user", "assistant"
    std::string content;
};

struct GenParams {
    int maxTokens = 512;
    float temperature = 0.0f; // 0 = greedy
    float topP = 0.95f;
    uint32_t seed = 42;
};

struct GenStats {
    int promptTokens = 0;
    int reusedTokens = 0;
    int generatedTokens = 0;
    double promptMs = 0;
    double genMs = 0;
};

// Thin, synchronous wrapper around llama.cpp. One request at a time
// (callers serialize through a worker thread); the KV cache prefix of the
// previous request is reused, which makes the shared system prompt free.
class LlmEngine {
public:
    LlmEngine();
    ~LlmEngine();
    LlmEngine(const LlmEngine&) = delete;
    LlmEngine& operator=(const LlmEngine&) = delete;

    static void globalInit();   // backend init, logging; call once

    bool load(const EngineParams& p, std::string* error = nullptr);
    void unload();
    bool isLoaded() const;
    const EngineParams& params() const { return params_; }
    std::string modelName() const;

    // Returns the generated text, or nullopt on error / cancellation.
    std::optional<std::string> chat(const std::vector<ChatMessage>& messages, const GenParams& gp,
                                     const std::atomic<bool>* cancel = nullptr, GenStats* stats = nullptr,
                                     std::string* error = nullptr);

    int countTokens(const std::string& text) const;

    static void setVerbose(bool v);

private:
    struct Templates;
    // Renders the chat template; returns prompt parts (text, isUserInput).
    std::vector<std::pair<std::string, bool>> applyTemplate(const std::vector<ChatMessage>& messages) const;
    bool evalTokens(const int32_t* tokens, int n, int pos0, bool wantLogits);

    mutable std::mutex mu_;
    EngineParams params_;
    llama_model* model_ = nullptr;
    llama_context* ctx_ = nullptr;
    llama_batch_ext* batch_ = nullptr;
    std::unique_ptr<Templates> templates_;
    std::vector<int32_t> cached_;          // tokens currently in KV cache (seq 0)
    const std::atomic<bool>* cancel_ = nullptr;
};

} // namespace gk
