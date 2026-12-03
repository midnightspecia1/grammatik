#include "core/HardwareProbe.h"
#include "core/LlmEngine.h"

#include "ggml-backend.h"

#include <thread>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#else
#include <unistd.h>
#endif

namespace gk {

namespace {
double totalRamGb() {
#ifdef _WIN32
    MEMORYSTATUSEX st{sizeof(st)};
    if (GlobalMemoryStatusEx(&st)) return double(st.ullTotalPhys) / (1024.0 * 1024 * 1024);
    return 0;
#elif defined(__APPLE__)
    int64_t mem = 0;
    size_t len = sizeof(mem);
    sysctlbyname("hw.memsize", &mem, &len, nullptr, 0);
    return double(mem) / (1024.0 * 1024 * 1024);
#else
    return double(sysconf(_SC_PHYS_PAGES)) * double(sysconf(_SC_PAGE_SIZE)) / (1024.0 * 1024 * 1024);
#endif
}
} // namespace

HardwareInfo probeHardware() {
    LlmEngine::globalInit();
    HardwareInfo hw;
    hw.logicalCores = (int)std::thread::hardware_concurrency();
    hw.ramGb = totalRamGb();
    for (size_t i = 0; i < ggml_backend_dev_count(); ++i) {
        ggml_backend_dev_t dev = ggml_backend_dev_get(i);
        auto type = ggml_backend_dev_type(dev);
        if (type != GGML_BACKEND_DEVICE_TYPE_GPU && type != GGML_BACKEND_DEVICE_TYPE_IGPU) continue;
        size_t freeMem = 0, total = 0;
        ggml_backend_dev_memory(dev, &freeMem, &total);
        double gb = double(total) / (1024.0 * 1024 * 1024);
        if (gb > hw.gpuVramGb) {
            hw.gpuVramGb = gb;
            hw.gpuName = ggml_backend_dev_description(dev);
        }
    }
    return hw;
}

std::string recommendModelId(const HardwareInfo& hw) {
    // Gemma 4 E4B: best speed/quality balance in benchmarks (prompt-prefix cache works,
    // ~0.7 s per sentence on a modern CPU). Leave room for the user's own apps.
    if (hw.gpuVramGb >= 6) return "gemma-4-e4b";
    if (hw.ramGb >= 15 && hw.logicalCores >= 8) return "gemma-4-e4b";
    return "gemma-4-e2b";
}

} // namespace gk
