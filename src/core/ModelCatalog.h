#pragma once
#include <string>
#include <vector>

namespace gk {

enum class ModelTier { Light, Default, Polish, Quality };

struct ModelInfo {
    std::string id;           // stable id used in config
    std::string displayName;
    std::string fileName;     // local file name inside the models dir
    std::string url;          // direct download URL (Hugging Face)
    double sizeGb;
    double minRamGb;          // rough RAM (or VRAM when offloaded) needed
    ModelTier tier;
    std::string note;
};

const std::vector<ModelInfo>& modelCatalog();
const ModelInfo* findModelById(const std::string& id);
const ModelInfo* findModelByFile(const std::string& fileName);
const char* tierName(ModelTier t);

} // namespace gk
