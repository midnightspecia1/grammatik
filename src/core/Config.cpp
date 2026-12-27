#include "core/Config.h"

#include "nlohmann/json.hpp"

#include <filesystem>
#include <fstream>

namespace gk {

using json = nlohmann::json;

namespace {
template <typename T>
void get(const json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it == j.end()) return;
    try {
        out = it->get<T>();
    } catch (...) {
    }
}

std::filesystem::path u8path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
} // namespace

Config Config::load(const std::string& path, bool* existed) {
    Config c;
    std::ifstream f(u8path(path), std::ios::binary);
    if (existed) *existed = f.good();
    if (!f) return c;
    json j = json::parse(f, nullptr, false, true);
    if (j.is_discarded() || !j.is_object()) return c;
    get(j, "enabled", c.enabled);
    get(j, "modelsDir", c.modelsDir);
    get(j, "modelFile", c.modelFile);
    get(j, "gpuLayers", c.gpuLayers);
    get(j, "contextSize", c.contextSize);
    get(j, "threads", c.threads);
    get(j, "idleUnloadMinutes", c.idleUnloadMinutes);
    get(j, "debounceMs", c.debounceMs);
    get(j, "maxTextLength", c.maxTextLength);
    get(j, "rewriteStyle", c.rewriteStyle);
    get(j, "underlines", c.underlines);
    get(j, "badgeScale", c.badgeScale);
    get(j, "ignoredApps", c.ignoredApps);
    get(j, "verboseLog", c.verboseLog);
    if (auto it = j.find("hotkeys"); it != j.end() && it->is_object()) {
        get(*it, "showSuggestions", c.hotkeys.showSuggestions);
        get(*it, "applyAll", c.hotkeys.applyAll);
        get(*it, "applyCurrent", c.hotkeys.applyCurrent);
        get(*it, "skipCurrent", c.hotkeys.skipCurrent);
        get(*it, "rewrite", c.hotkeys.rewrite);
    }
    if (c.contextSize < 512) c.contextSize = 512;
    if (c.debounceMs < 100) c.debounceMs = 100;
    if (!(c.badgeScale >= 0.5)) c.badgeScale = 0.5;   // also catches NaN
    if (c.badgeScale > 3.0) c.badgeScale = 3.0;
    return c;
}

bool Config::save(const std::string& path) const {
    json j = {
        {"enabled", enabled},
        {"modelsDir", modelsDir},
        {"modelFile", modelFile},
        {"gpuLayers", gpuLayers},
        {"contextSize", contextSize},
        {"threads", threads},
        {"idleUnloadMinutes", idleUnloadMinutes},
        {"debounceMs", debounceMs},
        {"maxTextLength", maxTextLength},
        {"rewriteStyle", rewriteStyle},
        {"underlines", underlines},
        {"badgeScale", badgeScale},
        {"ignoredApps", ignoredApps},
        {"verboseLog", verboseLog},
        {"hotkeys",
         {{"showSuggestions", hotkeys.showSuggestions},
          {"applyAll", hotkeys.applyAll},
          {"applyCurrent", hotkeys.applyCurrent},
          {"skipCurrent", hotkeys.skipCurrent},
          {"rewrite", hotkeys.rewrite}}},
    };
    std::error_code ec;
    auto p = u8path(path);
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << j.dump(2);
    return bool(f);
}

} // namespace gk
