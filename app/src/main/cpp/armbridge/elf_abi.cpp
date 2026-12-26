#include "elf_abi.h"

#include <cerrno>
#include <cstring>
#include <elf.h>
#include <fcntl.h>
#include <unistd.h>

namespace levi::armbridge {
namespace {

constexpr size_t kMinElfHeaderSize = EI_NIDENT + 4;

uint16_t ReadLe16(const uint8_t *bytes) {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(bytes[0]) |
        (static_cast<uint16_t>(bytes[1]) << 8));
}

uint16_t ReadBe16(const uint8_t *bytes) {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(bytes[0]) << 8) |
        static_cast<uint16_t>(bytes[1]));
}

}

ModAbi DetectElfAbiFromMemory(const uint8_t *data, size_t size) {
    if (data == nullptr || size < kMinElfHeaderSize) {
        return ModAbi::Invalid;
    }
    if (std::memcmp(data, ELFMAG, SELFMAG) != 0) {
        return ModAbi::Invalid;
    }

    const uint8_t elfClass = data[EI_CLASS];
    const uint8_t elfData = data[EI_DATA];
    if (elfData != ELFDATA2LSB && elfData != ELFDATA2MSB) {
        return ModAbi::Other;
    }

    const uint16_t machine = elfData == ELFDATA2MSB
                                 ? ReadBe16(data + EI_NIDENT + 2)
                                 : ReadLe16(data + EI_NIDENT + 2);
    if (elfClass == ELFCLASS32 && machine == EM_ARM) {
        return ModAbi::Arm32;
    }
    if (elfClass == ELFCLASS64 && machine == EM_AARCH64) {
        return ModAbi::Arm64;
    }
    return ModAbi::Other;
}

ModAbi DetectElfAbi(const char *path) {
    if (path == nullptr || path[0] == '\0') {
        return ModAbi::Invalid;
    }

    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return ModAbi::Invalid;
    }

    uint8_t header[kMinElfHeaderSize]{};
    size_t totalRead = 0;
    while (totalRead < kMinElfHeaderSize) {
        const ssize_t count = ::read(fd, header + totalRead, kMinElfHeaderSize - totalRead);
        if (count > 0) {
            totalRead += static_cast<size_t>(count);
            continue;
        }
        if (count == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        ::close(fd);
        return ModAbi::Invalid;
    }

    ::close(fd);
    if (totalRead < kMinElfHeaderSize) {
        return ModAbi::Invalid;
    }
    return DetectElfAbiFromMemory(header, totalRead);
}

ModAbi DetectElfAbi(const std::string &path) {
    return DetectElfAbi(path.c_str());
}

const char *ModAbiName(ModAbi abi) {
    switch (abi) {
        case ModAbi::Arm32:
            return "armeabi-v7a";
        case ModAbi::Arm64:
            return "arm64-v8a";
        case ModAbi::Other:
            return "other";
        case ModAbi::Invalid:
        default:
            return "invalid";
    }
}

}
