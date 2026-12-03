// grammatik-cli: test the engine, prompts and models without the UI.
//
//   grammatik-cli --hw
//   echo "i has a apple" | grammatik-cli -m models/x.gguf
//   echo "hey can u send me the file" | grammatik-cli -m models/x.gguf --rewrite formal
//   grammatik-cli -m models/x.gguf --corpus tests/corpus/en.tsv
#include "core/CorrectionService.h"
#include "core/HardwareProbe.h"
#include "core/LangDetect.h"
#include "core/LlmEngine.h"
#include "core/ModelCatalog.h"
#include "core/SuggestionSession.h"
#include "core/TextDiff.h"
#include "core/Utf.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <psapi.h>
#endif

using namespace gk;

namespace {

void usage() {
    std::puts(
        "usage: grammatik-cli [options]\n"
        "  -m, --model PATH        GGUF model file\n"
        "  --ngl N                 GPU layers (-1 = all, 0 = CPU only)\n"
        "  --ctx N                 context size (default 2048)\n"
        "  -t, --threads N         CPU threads (0 = auto)\n"
        "  --rewrite STYLE         rewrite stdin (formal|casual|friendly|concise|business|clear)\n"
        "  --corpus FILE.tsv       run corpus: each line 'input<TAB>expected'\n"
        "  --hw                    print hardware info and recommended model\n"
        "  --models                print the model catalog\n"
        "  -v                      verbose llama.cpp logging\n");
}

double peakRamMb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return pmc.PeakWorkingSetSize / 1048576.0;
#endif
    return 0;
}

std::string readAll(std::istream& in) {
    std::stringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

int runCorpus(CorrectionService& svc, const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", path.c_str());
        return 1;
    }
    std::string line;
    int total = 0, exact = 0, improved = 0, untouchedOk = 0;
    double totalMs = 0;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::u16string in = toUtf16(line.substr(0, tab));
        std::u16string expected = toUtf16(line.substr(tab + 1));
        auto t0 = std::chrono::steady_clock::now();
        std::string err;
        auto out = svc.correctChunk(in, detectLanguage(in), nullptr, &err);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        totalMs += ms;
        ++total;
        if (!out) {
            std::printf("ERR  %s\n", err.c_str());
            continue;
        }
        bool ok = *out == expected;
        if (ok) ++exact;
        if (in == expected && *out == in) ++untouchedOk;
        size_t dIn = editDistance(in, expected, 100000), dOut = editDistance(*out, expected, 100000);
        if (dOut < dIn) ++improved;
        std::printf("%s %6.0fms  %s\n", ok ? "OK  " : "DIFF", ms, toUtf8(*out).c_str());
        if (!ok) std::printf("     expected  %s\n", toUtf8(expected).c_str());
    }
    std::printf("\n%d items | exact %d (%.0f%%) | closer to expected %d | avg %.0f ms | peak RAM %.0f MB\n", total, exact,
                total ? 100.0 * exact / total : 0.0, improved, total ? totalMs / total : 0.0, peakRamMb());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    EngineParams ep;
    std::string rewriteStyle, corpus;
    bool hw = false, models = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "-m" || a == "--model") ep.modelPath = next();
        else if (a == "--ngl") ep.nGpuLayers = std::atoi(next().c_str());
        else if (a == "--ctx") ep.nCtx = std::atoi(next().c_str());
        else if (a == "-t" || a == "--threads") ep.nThreads = std::atoi(next().c_str());
        else if (a == "--rewrite") rewriteStyle = next();
        else if (a == "--corpus") corpus = next();
        else if (a == "--hw") hw = true;
        else if (a == "--models") models = true;
        else if (a == "-v") LlmEngine::setVerbose(true);
        else { usage(); return a == "-h" || a == "--help" ? 0 : 1; }
    }

    if (models) {
        for (auto& m : modelCatalog())
            std::printf("%-16s %-8s %5.1f GB  %-28s %s\n  %s\n", m.id.c_str(), tierName(m.tier), m.sizeGb,
                        m.displayName.c_str(), m.note.c_str(), m.url.c_str());
        return 0;
    }
    if (hw) {
        auto h = probeHardware();
        std::printf("cores: %d\nRAM: %.1f GB\nGPU: %s (%.1f GB)\nrecommended model: %s\n", h.logicalCores, h.ramGb,
                    h.gpuName.empty() ? "none" : h.gpuName.c_str(), h.gpuVramGb, recommendModelId(h).c_str());
        return 0;
    }
    if (ep.modelPath.empty()) {
        usage();
        return 1;
    }

    LlmEngine engine;
    auto t0 = std::chrono::steady_clock::now();
    std::string err;
    if (!engine.load(ep, &err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    std::fprintf(stderr, "loaded %s in %.0f ms\n", engine.modelName().c_str(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    CorrectionService svc(engine);

    if (!corpus.empty()) return runCorpus(svc, corpus);

    std::u16string text = toUtf16(readAll(std::cin));
    if (!rewriteStyle.empty()) {
        RewriteStyle st;
        if (!parseStyle(rewriteStyle, st)) {
            std::fprintf(stderr, "unknown style %s\n", rewriteStyle.c_str());
            return 1;
        }
        auto r = svc.rewrite(text, st);
        if (!r.ok) {
            std::fprintf(stderr, "error: %s\n", r.error.c_str());
            return 1;
        }
        std::printf("%s\n\n[%.0f ms]\n", toUtf8(r.text).c_str(), r.ms);
        return 0;
    }

    auto r = svc.check(text);
    if (!r.ok) {
        std::fprintf(stderr, "error: %s\n", r.error.c_str());
        return 1;
    }
    std::printf("language: %s, %d sentence(s), %zu suggestion(s), %.0f ms\n", langName(r.lang), r.chunksTotal,
                r.suggestions.size(), r.ms);
    for (auto& s : r.suggestions)
        std::printf("  [%s] \"%s\" -> \"%s\"\n", kindName(s.kind), toUtf8(s.original).c_str(),
                    toUtf8(s.edit.replacement).c_str());
    SuggestionSession session(text, r.suggestions);
    session.acceptAll();
    std::printf("\n%s\n", toUtf8(session.text()).c_str());
    return 0;
}
