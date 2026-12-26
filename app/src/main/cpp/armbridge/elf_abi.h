#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace levi::armbridge {

enum class ModAbi : int {
    Invalid = 0,
    Arm32 = 1,
    Arm64 = 2,
    Other = 3,
};

ModAbi DetectElfAbiFromMemory(const uint8_t *data, size_t size);
ModAbi DetectElfAbi(const char *path);
ModAbi DetectElfAbi(const std::string &path);
const char *ModAbiName(ModAbi abi);

}
