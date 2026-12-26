#include <android/log.h>
#include <jni.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "protocol.h"

namespace {

constexpr const char *kLogTag = "ArmBridgeClient";
constexpr int kSocketTimeoutSeconds = 5;
constexpr size_t kMaxLogFramesBeforeResult = 64;

std::mutex g_client_mutex;
int g_socket_fd = -1;
uint32_t g_next_request_id = 1;

bool ReadJavaString(JNIEnv *env, jstring jvalue, std::string &out) {
    if (env == nullptr || jvalue == nullptr) {
        return false;
    }
    const char *chars = env->GetStringUTFChars(jvalue, nullptr);
    if (chars == nullptr) {
        return false;
    }
    out.assign(chars);
    env->ReleaseStringUTFChars(jvalue, chars);
    return true;
}

bool ValidateSocketName(const std::string &socketName) {
    const size_t prefixLen = std::strlen(levi::armbridge::kBridgeSocketPrefix);
    if (socketName.size() <= prefixLen) {
        return false;
    }
    if (socketName.compare(0, prefixLen, levi::armbridge::kBridgeSocketPrefix) != 0) {
        return false;
    }
    sockaddr_un sample{};
    return socketName.size() < sizeof(sample.sun_path);
}

void CloseSocketLocked() {
    if (g_socket_fd >= 0) {
        ::close(g_socket_fd);
        g_socket_fd = -1;
    }
}

void SetSocketTimeout(int fd, int seconds) {
    timeval tv{};
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

bool SendAll(int fd, const void *buffer, size_t size) {
    const auto *cursor = static_cast<const uint8_t *>(buffer);
    size_t sent = 0;
    while (sent < size) {
        const ssize_t written = ::send(fd, cursor + sent, size - sent, MSG_NOSIGNAL);
        if (written > 0) {
            sent += static_cast<size_t>(written);
            continue;
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
    return true;
}

bool RecvAll(int fd, void *buffer, size_t size) {
    auto *cursor = static_cast<uint8_t *>(buffer);
    size_t received = 0;
    while (received < size) {
        const ssize_t count = ::recv(fd, cursor + received, size - received, 0);
        if (count > 0) {
            received += static_cast<size_t>(count);
            continue;
        }
        if (count < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
    return true;
}

bool SendFrame(
    int fd,
    levi::armbridge::BridgeMessageType type,
    uint32_t requestId,
    const uint8_t *payload,
    uint32_t payloadSize) {
    if (payloadSize > levi::armbridge::kBridgeMaxPayloadSize) {
        return false;
    }

    uint8_t rawHeader[sizeof(levi::armbridge::BridgeFrameHeader)]{};
    levi::armbridge::WriteLe32(rawHeader, levi::armbridge::kBridgeMagic);
    levi::armbridge::WriteLe32(rawHeader + 4, static_cast<uint32_t>(type));
    levi::armbridge::WriteLe32(rawHeader + 8, requestId);
    levi::armbridge::WriteLe32(rawHeader + 12, payloadSize);

    if (!SendAll(fd, rawHeader, sizeof(rawHeader))) {
        return false;
    }
    if (payloadSize > 0) {
        return payload != nullptr && SendAll(fd, payload, payloadSize);
    }
    return true;
}

bool RecvFrame(
    int fd,
    levi::armbridge::BridgeFrameHeader &header,
    std::vector<uint8_t> &payload) {
    uint8_t rawHeader[sizeof(levi::armbridge::BridgeFrameHeader)]{};
    if (!RecvAll(fd, rawHeader, sizeof(rawHeader))) {
        return false;
    }

    header.magic = levi::armbridge::ReadLe32(rawHeader);
    header.type = levi::armbridge::ReadLe32(rawHeader + 4);
    header.request_id = levi::armbridge::ReadLe32(rawHeader + 8);
    header.payload_size = levi::armbridge::ReadLe32(rawHeader + 12);

    if (header.magic != levi::armbridge::kBridgeMagic) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Invalid frame magic: 0x%08x", header.magic);
        return false;
    }
    if (header.payload_size > levi::armbridge::kBridgeMaxPayloadSize) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Oversized frame payload: %u", header.payload_size);
        return false;
    }

    payload.resize(header.payload_size);
    if (header.payload_size > 0) {
        return RecvAll(fd, payload.data(), payload.size());
    }
    return true;
}

bool WaitForResult(
    int fd,
    uint32_t expectedRequestId,
    uint32_t &statusOut,
    std::string &detailOut) {
    levi::armbridge::BridgeFrameHeader header{};
    std::vector<uint8_t> payload;

    for (size_t i = 0; i < kMaxLogFramesBeforeResult; ++i) {
        if (!RecvFrame(fd, header, payload)) {
            return false;
        }
        const auto type = static_cast<levi::armbridge::BridgeMessageType>(header.type);
        if (type == levi::armbridge::BridgeMessageType::Log) {
            if (!payload.empty()) {
                __android_log_print(
                    ANDROID_LOG_INFO,
                    kLogTag,
                    "%.*s",
                    static_cast<int>(payload.size()),
                    reinterpret_cast<const char *>(payload.data()));
            }
            continue;
        }
        if (type != levi::armbridge::BridgeMessageType::Result) {
            __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Unexpected frame type: %u", header.type);
            return false;
        }
        if (header.request_id != expectedRequestId || payload.size() < sizeof(uint32_t)) {
            return false;
        }
        statusOut = levi::armbridge::ReadLe32(payload.data());
        if (payload.size() > sizeof(uint32_t)) {
            detailOut.assign(
                reinterpret_cast<const char *>(payload.data() + sizeof(uint32_t)),
                payload.size() - sizeof(uint32_t));
        } else {
            detailOut.clear();
        }
        return true;
    }

    return false;
}

bool AppendLengthPrefixedString(std::vector<uint8_t> &out, const std::string &value) {
    if (value.size() > levi::armbridge::kBridgeMaxPayloadSize) {
        return false;
    }
    if (out.size() + sizeof(uint32_t) + value.size() > levi::armbridge::kBridgeMaxPayloadSize) {
        return false;
    }
    const size_t offset = out.size();
    out.resize(offset + sizeof(uint32_t) + value.size());
    levi::armbridge::WriteLe32(out.data() + offset, static_cast<uint32_t>(value.size()));
    if (!value.empty()) {
        std::memcpy(out.data() + offset + sizeof(uint32_t), value.data(), value.size());
    }
    return true;
}

uint32_t NextRequestIdLocked() {
    const uint32_t id = g_next_request_id++;
    if (g_next_request_id == 0) {
        g_next_request_id = 1;
    }
    return id;
}

std::string DefaultSocketName() {
    return std::string(levi::armbridge::kBridgeSocketPrefix) +
           std::to_string(::getuid()) + "-default";
}

}

extern "C" JNIEXPORT jstring JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeConnect(
    JNIEnv *env,
    jclass,
    jstring jsocketName) {
    std::string socketName;
    if (jsocketName == nullptr || !ReadJavaString(env, jsocketName, socketName) || socketName.empty()) {
        socketName = DefaultSocketName();
    }
    if (!ValidateSocketName(socketName)) {
        const std::string msg = "Invalid bridge socket name: " + socketName;
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "%s", msg.c_str());
        return env->NewStringUTF(msg.c_str());
    }

    std::lock_guard<std::mutex> lock(g_client_mutex);
    CloseSocketLocked();

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        const int err = errno;
        const std::string msg = "Bridge socket creation failed (errno=" + std::to_string(err) + ")";
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "%s", msg.c_str());
        return env->NewStringUTF(msg.c_str());
    }

    SetSocketTimeout(fd, kSocketTimeoutSeconds);

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    std::memcpy(addr.sun_path + 1, socketName.data(), socketName.size());
    const auto addrLen = static_cast<socklen_t>(
        offsetof(sockaddr_un, sun_path) + 1 + socketName.size());

    if (::connect(fd, reinterpret_cast<const sockaddr *>(&addr), addrLen) != 0) {
        const int err = errno;
        const std::string msg =
            "Bridge connect failed for " + socketName + " (errno=" + std::to_string(err) + ")";
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "%s", msg.c_str());
        ::close(fd);
        return env->NewStringUTF(msg.c_str());
    }

    uint8_t helloPayload[sizeof(uint32_t)]{};
    levi::armbridge::WriteLe32(helloPayload, levi::armbridge::kBridgeProtocolVersion);
    const uint32_t requestId = NextRequestIdLocked();

    uint32_t status = 1;
    std::string detail;
    if (!SendFrame(fd, levi::armbridge::BridgeMessageType::Hello, requestId, helloPayload, sizeof(helloPayload)) ||
        !WaitForResult(fd, requestId, status, detail)) {
        const std::string msg = "Bridge handshake failed for " + socketName;
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "%s", msg.c_str());
        ::close(fd);
        return env->NewStringUTF(msg.c_str());
    }
    if (status != levi::armbridge::kBridgeStatusOk) {
        const std::string msg =
            detail.empty()
                ? "Bridge handshake rejected (status=" + std::to_string(status) + ")"
                : detail;
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "%s", msg.c_str());
        ::close(fd);
        return env->NewStringUTF(msg.c_str());
    }

    g_socket_fd = fd;
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "Connected to %s", socketName.c_str());
    return nullptr;
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeSendLoadMod(
    JNIEnv *env,
    jclass,
    jstring jmodId,
    jstring jpath) {
    std::string modId;
    std::string path;
    if (!ReadJavaString(env, jmodId, modId) || modId.empty()) {
        return env->NewStringUTF("Mod id is null or empty");
    }
    if (!ReadJavaString(env, jpath, path) || path.empty()) {
        return env->NewStringUTF("Mod path is null or empty");
    }

    std::vector<uint8_t> payload;
    payload.reserve(sizeof(uint32_t) * 2 + modId.size() + path.size());
    if (!AppendLengthPrefixedString(payload, modId) || !AppendLengthPrefixedString(payload, path)) {
        return env->NewStringUTF("LoadMod payload exceeds maximum frame size");
    }

    std::lock_guard<std::mutex> lock(g_client_mutex);
    if (g_socket_fd < 0) {
        return env->NewStringUTF("Bridge client is not connected");
    }

    const uint32_t requestId = NextRequestIdLocked();
    uint32_t status = 1;
    std::string detail;
    if (!SendFrame(
            g_socket_fd,
            levi::armbridge::BridgeMessageType::LoadMod,
            requestId,
            payload.data(),
            static_cast<uint32_t>(payload.size())) ||
        !WaitForResult(g_socket_fd, requestId, status, detail)) {
        const std::string msg = "Failed sending LoadMod for " + modId;
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "%s", msg.c_str());
        CloseSocketLocked();
        return env->NewStringUTF(msg.c_str());
    }

    if (status != levi::armbridge::kBridgeStatusOk) {
        const std::string msg =
            detail.empty()
                ? "Host rejected mod " + modId + " (status=" + std::to_string(status) + ")"
                : detail;
        __android_log_print(
            ANDROID_LOG_WARN,
            kLogTag,
            "Host rejected mod %s (status=%u detail=%s)",
            modId.c_str(),
            status,
            msg.c_str());
        return env->NewStringUTF(msg.c_str());
    }

    return nullptr;
}

extern "C" JNIEXPORT void JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeDisconnect(
    JNIEnv *,
    jclass) {
    std::lock_guard<std::mutex> lock(g_client_mutex);
    if (g_socket_fd >= 0) {
        SendFrame(g_socket_fd, levi::armbridge::BridgeMessageType::Bye, NextRequestIdLocked(), nullptr, 0);
        CloseSocketLocked();
    }
}
