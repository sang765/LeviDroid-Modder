#pragma once

#include <cstddef>
#include <cstdint>

namespace levi::armbridge {

inline constexpr uint32_t kBridgeMagic = 0x4C564252u;
inline constexpr uint32_t kBridgeProtocolVersion = 1u;
inline constexpr uint32_t kBridgeMaxPayloadSize = 1024u * 1024u;
inline constexpr uint32_t kBridgeStatusOk = 0u;
inline constexpr const char *kBridgeSocketPrefix = "levi-armbridge-";

inline constexpr int kBridgeRoleUnknown = 0;
inline constexpr int kBridgeRoleHostArm64 = 1;
inline constexpr int kBridgeRoleClientArm32 = 2;

enum class BridgeMessageType : uint32_t {
    Hello = 1,
    LoadMod = 2,
    EnableMods = 3,
    DisableMods = 4,
    Log = 5,
    Result = 6,
    Bye = 7,
};

struct __attribute__((packed)) BridgeFrameHeader {
    uint32_t magic;
    uint32_t type;
    uint32_t request_id;
    uint32_t payload_size;
};

static_assert(sizeof(BridgeFrameHeader) == 16, "BridgeFrameHeader must be 16 bytes");
static_assert(
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__,
    "Bridge wire protocol requires little-endian byte order");

inline uint32_t ReadLe32(const uint8_t *bytes) {
    return static_cast<uint32_t>(bytes[0]) |
           (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) |
           (static_cast<uint32_t>(bytes[3]) << 24);
}

inline void WriteLe32(uint8_t *bytes, uint32_t value) {
    bytes[0] = static_cast<uint8_t>(value & 0xFFu);
    bytes[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    bytes[2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    bytes[3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
}

}
