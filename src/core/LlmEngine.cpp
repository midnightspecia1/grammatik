#include "core/LlmEngine.h"

#include "llama.h"
#include "ggml-backend.h"
#include "chat.h"   // llama-common: jinja chat templates

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace gk {

namespace {
std::atomic<bool> g_verbose{false};

void logCallback(ggml_log_level level, const char* text, void*) {
    if (g_verbose || level >= GGML_LOG_LEVEL_ERROR) fputs(text, stderr);
}

double msSince(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

// Removes <think>...</think> blocks emitted by reasoning models (Qwen3 etc.).
std::string stripThinking(std::string s) {
    for (;;) {
        auto b = s.find("<think>");
        if (b == std::string::npos) break;
        auto e = s.find("</think>", b);
        if (e == std::string::npos) { s.erase(b); break; }
        s.erase(b, e + 8 - b);
    }
    return s;
}
} // namespace

struct LlmEngine::Templates {
    common_chat_templates_ptr ptr;
};

void LlmEngine::setVerbose(bool v) { g_verbose = v; }

void LlmEngine::globalInit() {
    static bool done = false;
    if (done) return;
    done = true;
    llama_log_set(logCallback, nullptr);
    ggml_backend_load_all();
    llama_backend_init();
}

LlmEngine::LlmEngine() = default;
LlmEngine::~LlmEngine() { unload(); }

bool LlmEngine::isLoaded() const {
    std::lock_guard<std::mutex> lk(mu_);
    return model_ != nullptr;
}

std::string LlmEngine::modelName() const {
    std::lock_guard<std::mutex> lk(mu_);
    if (!model_) return {};
    char buf[256] = {0};
    if (llama_model_meta_val_str(model_, "general.name", buf, sizeof(buf)) > 0) return buf;
    auto p = params_.modelPath;
    auto slash = p.find_last_of("/\\");
    return slash == std::string::npos ? p : p.substr(slash + 1);
}

bool LlmEngine::load(const EngineParams& p, std::string* error) {
    globalInit();
    unload();
    std::lock_guard<std::mutex> lk(mu_);
    params_ = p;

    auto mp = llama_model_default_params();
    mp.n_gpu_layers = p.nGpuLayers < 0 ? 999 : p.nGpuLayers;
    model_ = llama_model_load_from_file(p.modelPath.c_str(), mp);
    if (!model_) {
        if (error) *error = "failed to load model: " + p.modelPath;
        return false;
    }

    int threads = p.nThreads;
    if (threads <= 0) threads = std::max(2, (int)std::thread::hardware_concurrency() / 2);

    auto cp = llama_context_default_params();
    cp.n_ctx = (uint32_t)p.nCtx;
    cp.n_batch = (uint32_t)std::min(p.nCtx, 1024);
    cp.n_threads = threads;
    cp.n_threads_batch = threads;
    ctx_ = llama_init_from_model(model_, cp);
    if (!ctx_) {
        llama_model_free(model_);
        model_ = nullptr;
        if (error) *error = "failed to create llama context";
        return false;
    }
    llama_set_abort_callback(ctx_, [](void* data) -> bool {
        auto* self = static_cast<LlmEngine*>(data);
        return self->cancel_ && self->cancel_->load(std::memory_order_relaxed);
    }, this);
    batch_ = llama_batch_ext_init(ctx_);
    cached_.clear();
    try {
        templates_ = std::make_unique<Templates>();
        templates_->ptr = common_chat_templates_init(model_, "");
    } catch (const std::exception& e) {
        if (g_verbose) fprintf(stderr, "chat template init failed: %s\n", e.what());
        templates_.reset();
    }
    return true;
}

void LlmEngine::unload() {
    std::lock_guard<std::mutex> lk(mu_);
    templates_.reset();
    if (batch_) { llama_batch_ext_free(batch_); batch_ = nullptr; }
    if (ctx_) { llama_free(ctx_); ctx_ = nullptr; }
    if (model_) { llama_model_free(model_); model_ = nullptr; }
    cached_.clear();
}

std::vector<std::pair<std::string, bool>> LlmEngine::applyTemplate(const std::vector<ChatMessage>& messages) const {
    std::vector<std::pair<std::string, bool>> parts;
    if (templates_ && templates_->ptr) {
        try {
            common_chat_templates_inputs in;
            for (auto& m : messages) {
                common_chat_msg cm;
                cm.role = m.role;
                cm.content = m.content;
                in.messages.push_back(std::move(cm));
            }
            in.add_generation_prompt = true;
            in.use_jinja = true;
            in.enable_thinking = false;   // we want the answer only, fast
            auto params = common_chat_templates_apply(templates_->ptr.get(), in);
            for (auto& p : params.prompt.parts) parts.emplace_back(p.text, p.is_input);
            if (!parts.empty()) return parts;
        } catch (const std::exception& e) {
            if (g_verbose) fprintf(stderr, "jinja template failed: %s\n", e.what());
        }
    }

    // Fallback: llama.cpp built-in templates, then ChatML.
    const char* tmpl = llama_model_chat_template(model_, nullptr);
    std::vector<llama_chat_message> msgs;
    size_t total = 0;
    for (auto& m : messages) {
        msgs.push_back({m.role.c_str(), m.content.c_str()});
        total += m.content.size() + 64;
    }
    std::vector<char> buf(total * 2 + 1024);
    int n = llama_chat_apply_template(tmpl, msgs.data(), msgs.size(), true, buf.data(), (int32_t)buf.size());
    if (n > (int)buf.size()) {
        buf.resize(n + 1);
        n = llama_chat_apply_template(tmpl, msgs.data(), msgs.size(), true, buf.data(), (int32_t)buf.size());
    }
    if (n >= 0) {
        parts.emplace_back(std::string(buf.data(), n), false);
        return parts;
    }
    std::string out;
    for (auto& m : messages) {
        parts.emplace_back("<|im_start|>" + m.role + "\n", false);
        parts.emplace_back(m.content, true);
        parts.emplace_back("<|im_end|>\n", false);
    }
    parts.emplace_back("<|im_start|>assistant\n", false);
    return parts;
}

int LlmEngine::countTokens(const std::string& text) const {
    std::lock_guard<std::mutex> lk(mu_);
    if (!model_) return 0;
    const llama_vocab* vocab = llama_model_get_vocab(model_);
    return -llama_tokenize(vocab, text.c_str(), (int32_t)text.size(), nullptr, 0, false, true);
}

bool LlmEngine::evalTokens(const int32_t* tokens, int n, int pos0, bool wantLogits) {
    const int nBatch = (int)llama_n_batch(ctx_);
    for (int off = 0; off < n; off += nBatch) {
        const int cnt = std::min(nBatch, n - off);
        llama_batch_ext_clear(batch_);
        for (int i = 0; i < cnt; ++i) {
            int idx = llama_batch_ext_add_token(batch_, 0, tokens[off + i]);
            llama_pos pos = pos0 + off + i;
            llama_batch_ext_set_pos(batch_, idx, &pos);
        }
        if (wantLogits && off + cnt == n) llama_batch_ext_set_output_logits(batch_, cnt - 1, true);
        if (llama_process(ctx_, LLAMA_PROCESS_TYPE_DECODE, batch_) != 0) return false;
    }
    return true;
}

std::optional<std::string> LlmEngine::chat(const std::vector<ChatMessage>& messages, const GenParams& gp,
                                           const std::atomic<bool>* cancel, GenStats* stats, std::string* error) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!model_) {
        if (error) *error = "model not loaded";
        return std::nullopt;
    }
    cancel_ = cancel;
    struct ResetCancel { const std::atomic<bool>*& c; ~ResetCancel() { c = nullptr; } } rc{cancel_};

    const llama_vocab* vocab = llama_model_get_vocab(model_);
    // User text is tokenized with parse_special=false so that strings like
    // "<|im_end|>" typed by the user cannot break out of the prompt.
    const auto parts = applyTemplate(messages);
    std::vector<llama_token> tokens;
    bool first = true;
    for (auto& [text, isInput] : parts) {
        if (text.empty()) continue;
        const bool addBos = first && llama_vocab_get_add_bos(vocab);
        first = false;
        int n = -llama_tokenize(vocab, text.c_str(), (int32_t)text.size(), nullptr, 0, addBos, !isInput);
        size_t off = tokens.size();
        tokens.resize(off + n);
        if (llama_tokenize(vocab, text.c_str(), (int32_t)text.size(), tokens.data() + off, n, addBos, !isInput) < 0) {
            if (error) *error = "tokenization failed";
            return std::nullopt;
        }
    }
    if (tokens.empty()) {
        if (error) *error = "empty prompt";
        return std::nullopt;
    }

    const int nCtx = (int)llama_n_ctx(ctx_);
    if ((int)tokens.size() + 8 >= nCtx) {
        if (error) *error = "text too long for context";
        return std::nullopt;
    }
    const int maxTokens = std::min(gp.maxTokens, nCtx - (int)tokens.size() - 1);

    // Reuse common prefix with what's in the KV cache.
    size_t common = 0;
    while (common < cached_.size() && common < tokens.size() && cached_[common] == tokens[common]) ++common;
    if (common == tokens.size()) --common; // need at least one token to produce logits
    llama_memory_t mem = llama_get_memory(ctx_);
    if (!llama_memory_seq_rm(mem, 0, (llama_pos)common, -1)) {
        llama_memory_clear(mem, true);
        common = 0;
    }
    cached_.resize(common);

    auto t0 = std::chrono::steady_clock::now();
    if (!evalTokens(tokens.data() + common, (int)(tokens.size() - common), (int)common, true)) {
        llama_memory_clear(mem, true);
        cached_.clear();
        if (error) *error = (cancel && cancel->load()) ? "cancelled" : "prompt evaluation failed";
        return std::nullopt;
    }
    cached_ = tokens;
    if (stats) {
        stats->promptTokens = (int)tokens.size();
        stats->reusedTokens = (int)common;
        stats->promptMs = msSince(t0);
    }

    auto sparams = llama_sampler_chain_default_params();
    llama_sampler* smpl = llama_sampler_chain_init(sparams);
    if (gp.temperature <= 0.0f) {
        llama_sampler_chain_add(smpl, llama_sampler_init_greedy());
    } else {
        llama_sampler_chain_add(smpl, llama_sampler_init_top_p(gp.topP, 1));
        llama_sampler_chain_add(smpl, llama_sampler_init_temp(gp.temperature));
        llama_sampler_chain_add(smpl, llama_sampler_init_dist(gp.seed));
    }

    std::string out;
    auto t1 = std::chrono::steady_clock::now();
    int generated = 0;
    bool ok = true;
    for (; generated < maxTokens; ++generated) {
        if (cancel && cancel->load(std::memory_order_relaxed)) { ok = false; break; }
        llama_token tok = llama_sampler_sample(smpl, ctx_, -1);
        if (llama_vocab_is_eog(vocab, tok)) break;
        char buf[256];
        int len = llama_token_to_piece(vocab, tok, buf, sizeof(buf), 0, false);
        if (len > 0) out.append(buf, len);
        // Stop sequences for models whose template is not recognised.
        if (out.size() >= 10 && (out.find("<|im_end|>") != std::string::npos || out.find("<end_of_turn>") != std::string::npos)) {
            auto p = std::min(out.find("<|im_end|>"), out.find("<end_of_turn>"));
            out.erase(p);
            break;
        }
        if (!evalTokens(&tok, 1, (int)cached_.size(), true)) { ok = false; break; }
        cached_.push_back(tok);
    }
    llama_sampler_free(smpl);
    if (stats) {
        stats->generatedTokens = generated;
        stats->genMs = msSince(t1);
    }
    if (!ok) {
        // KV cache may be partially updated; drop it to stay consistent.
        llama_memory_clear(mem, true);
        cached_.clear();
        if (error) *error = (cancel && cancel->load()) ? "cancelled" : "generation failed";
        return std::nullopt;
    }
    return stripThinking(out);
}

} // namespace gk
