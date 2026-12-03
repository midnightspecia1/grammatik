#include "core/ModelCatalog.h"

namespace gk {

namespace {
std::string hf(const std::string& repo, const std::string& file) {
    return "https://huggingface.co/" + repo + "/resolve/main/" + file;
}
} // namespace

const std::vector<ModelInfo>& modelCatalog() {
    // Q4_K_M quantizations: best size/quality trade-off for this task.
    static const std::vector<ModelInfo> catalog = {
        {"gemma-4-e4b", "Gemma 4 E4B", "gemma-4-E4B-it-Q4_K_M.gguf",
         hf("unsloth/gemma-4-E4B-it-GGUF", "gemma-4-E4B-it-Q4_K_M.gguf"), 4.98, 6, ModelTier::Default,
         "Recommended: fast (~0.7 s/sentence on CPU), good EN and PL."},
        {"qwen3.5-4b", "Qwen3.5 4B", "Qwen3.5-4B-Q4_K_M.gguf",
         hf("unsloth/Qwen3.5-4B-GGUF", "Qwen3.5-4B-Q4_K_M.gguf"), 2.74, 4, ModelTier::Default,
         "Most accurate EN in tests, but ~3x slower (hybrid architecture, no prompt cache reuse)."},
        {"gemma-4-e2b", "Gemma 4 E2B", "gemma-4-E2B-it-Q4_K_M.gguf",
         hf("unsloth/gemma-4-E2B-it-GGUF", "gemma-4-E2B-it-Q4_K_M.gguf"), 3.11, 4, ModelTier::Light,
         "For weak CPUs / laptops. Fine for EN, weaker for PL."},
        {"bielik-4.5b-v3", "Bielik 4.5B v3 (Polish)", "Bielik-4.5B-v3.0-Instruct.Q8_0.gguf",
         hf("speakleash/Bielik-4.5B-v3.0-Instruct-GGUF", "Bielik-4.5B-v3.0-Instruct.Q8_0.gguf"), 5.0, 6, ModelTier::Polish,
         "Trained for Polish. Best PL quality at this size."},
        {"bielik-11b-v3.2", "Bielik 11B v3.2 (Polish)", "Bielik-11B-v3.2-Instruct.Q4_K_M.gguf",
         hf("speakleash/Bielik-11B-v3.2-Instruct-GGUF", "Bielik-11B-v3.2-Instruct.Q4_K_M.gguf"), 6.72, 8, ModelTier::Polish,
         "Top Polish quality, needs a GPU with 8+ GB."},
        {"qwen3.5-9b", "Qwen3.5 9B", "Qwen3.5-9B-Q4_K_M.gguf",
         hf("unsloth/Qwen3.5-9B-GGUF", "Qwen3.5-9B-Q4_K_M.gguf"), 5.68, 8, ModelTier::Quality,
         "Better rewrites, GPU 8+ GB recommended."},
        {"gemma-4-12b", "Gemma 4 12B", "gemma-4-12b-it-Q4_K_M.gguf",
         hf("unsloth/gemma-4-12b-it-GGUF", "gemma-4-12b-it-Q4_K_M.gguf"), 7.12, 10, ModelTier::Quality,
         "Best quality, GPU 10+ GB recommended."},
    };
    return catalog;
}

const ModelInfo* findModelById(const std::string& id) {
    for (auto& m : modelCatalog()) if (m.id == id) return &m;
    return nullptr;
}

const ModelInfo* findModelByFile(const std::string& fileName) {
    for (auto& m : modelCatalog()) if (m.fileName == fileName) return &m;
    return nullptr;
}

const char* tierName(ModelTier t) {
    switch (t) {
        case ModelTier::Light:   return "light";
        case ModelTier::Default: return "default";
        case ModelTier::Polish:  return "polish";
        case ModelTier::Quality: return "quality";
    }
    return "?";
}

} // namespace gk
