#pragma once
#include <string>

namespace gk {

struct HardwareInfo {
    int logicalCores = 0;
    double ramGb = 0;
    double gpuVramGb = 0;    // largest GPU device found by ggml backends (0 = none)
    std::string gpuName;
};

HardwareInfo probeHardware();

// Picks a catalog model id that fits the machine without hogging it.
std::string recommendModelId(const HardwareInfo& hw);

} // namespace gk
