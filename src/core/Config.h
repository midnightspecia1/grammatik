#pragma once
#include <string>
#include <vector>

namespace gk {

struct HotkeyConfig {
    std::string showSuggestions = "Ctrl+Alt+G";
    std::string applyAll = "Ctrl+Alt+Enter";
    std::string applyCurrent = "Ctrl+Alt+Right";
    std::string skipCurrent = "Ctrl+Alt+Down";
    std::string rewrite = "Ctrl+Alt+R";
};

struct Config {
    bool enabled = true;
    std::string modelsDir;        // empty = <app dir>/models
    std::string modelFile;        // file name inside modelsDir or absolute path; empty = auto
    int gpuLayers = -1;           // -1 = all
    int contextSize = 2048;
    int threads = 0;              // 0 = auto
    int idleUnloadMinutes = 10;   // 0 = never
    int debounceMs = 700;
    int maxTextLength = 4000;     // chars; longer fields are not checked automatically
    std::string rewriteStyle = "clear";
    bool underlines = true;        // red underline under words that have a suggestion
    double badgeScale = 1.0;      // size of the badge next to the line, 0.5..3
    HotkeyConfig hotkeys;
    std::vector<std::string> ignoredApps = {"keepass.exe", "1password.exe", "bitwarden.exe", "mstsc.exe"};
    bool verboseLog = false;

    static Config load(const std::string& path, bool* existed = nullptr);
    bool save(const std::string& path) const;
};

} // namespace gk
