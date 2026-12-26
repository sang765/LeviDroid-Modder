#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>

#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "elf_abi.h"

namespace {

constexpr const char *kLogTag = "ArmBridgeHost";

using LifecycleFn = bool (*)();

struct LoadedArm64Mod {
    std::string modId;
    std::string path;
    void *handle = nullptr;
    void *plModLoad = nullptr;
    LifecycleFn plModEnable = nullptr;
    LifecycleFn plModDisable = nullptr;
    LifecycleFn plModUnload = nullptr;
    void *leviModLoad = nullptr;
    bool enabled = false;
};

struct PendingLifecycleCall {
    std::string modId;
    std::string path;
    LifecycleFn fn = nullptr;
};

std::mutex g_mods_mutex;
std::vector<LoadedArm64Mod> g_loaded_mods;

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

bool HasLoadedPathLocked(const std::string &path) {
    for (const auto &entry : g_loaded_mods) {
        if (entry.path == path) {
            return true;
        }
    }
    return false;
}

void SetModEnabledState(const std::string &path, bool enabled) {
    std::lock_guard<std::mutex> lock(g_mods_mutex);
    for (auto &entry : g_loaded_mods) {
        if (entry.path == path) {
            entry.enabled = enabled;
            return;
        }
    }
}

}

extern "C" JNIEXPORT jstring JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeLoadArm64Mod(
    JNIEnv *env,
    jclass,
    jstring jmodId,
    jstring jpath) {
    std::string modId;
    std::string path;
    if (!ReadJavaString(env, jpath, path)) {
        return env->NewStringUTF("Mod path is null or unreadable");
    }
    if (path.empty()) {
        return env->NewStringUTF("Mod path is empty");
    }
    if (!ReadJavaString(env, jmodId, modId) || modId.empty()) {
        modId = path;
    }

    const levi::armbridge::ModAbi abi = levi::armbridge::DetectElfAbi(path);
    if (abi != levi::armbridge::ModAbi::Arm64) {
        const std::string msg =
            "Rejected non-arm64 ELF (" +
            std::string(levi::armbridge::ModAbiName(abi)) + "): " + path;
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "%s", msg.c_str());
        return env->NewStringUTF(msg.c_str());
    }

    {
        std::lock_guard<std::mutex> lock(g_mods_mutex);
        if (HasLoadedPathLocked(path)) {
            return nullptr;
        }
    }

    dlerror();
    void *handle = dlopen(path.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (handle == nullptr) {
        const char *err = dlerror();
        const std::string msg =
            "dlopen failed for " + modId + " (" + path + "): " + (err != nullptr ? err : "unknown error");
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "%s", msg.c_str());
        return env->NewStringUTF(msg.c_str());
    }

    LoadedArm64Mod entry;
    entry.modId = modId;
    entry.path = path;
    entry.handle = handle;
    entry.plModLoad = dlsym(handle, "PLMod_Load");
    entry.plModEnable = reinterpret_cast<LifecycleFn>(dlsym(handle, "PLMod_Enable"));
    entry.plModDisable = reinterpret_cast<LifecycleFn>(dlsym(handle, "PLMod_Disable"));
    entry.plModUnload = reinterpret_cast<LifecycleFn>(dlsym(handle, "PLMod_Unload"));
    entry.leviModLoad = dlsym(handle, "LeviMod_Load");

    bool duplicate = false;
    {
        std::lock_guard<std::mutex> lock(g_mods_mutex);
        if (HasLoadedPathLocked(path)) {
            duplicate = true;
        } else {
            __android_log_print(
                ANDROID_LOG_INFO,
                kLogTag,
                "Loaded %s (%s) (PLMod_Load=%d PLMod_Enable=%d PLMod_Disable=%d PLMod_Unload=%d LeviMod_Load=%d)",
                entry.modId.c_str(),
                entry.path.c_str(),
                entry.plModLoad != nullptr ? 1 : 0,
                entry.plModEnable != nullptr ? 1 : 0,
                entry.plModDisable != nullptr ? 1 : 0,
                entry.plModUnload != nullptr ? 1 : 0,
                entry.leviModLoad != nullptr ? 1 : 0);
            g_loaded_mods.push_back(std::move(entry));
        }
    }

    if (duplicate) {
        dlclose(handle);
    }
    return nullptr;
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeEnableArm64Mods(
    JNIEnv *env,
    jclass) {
    std::vector<PendingLifecycleCall> pending;
    {
        std::lock_guard<std::mutex> lock(g_mods_mutex);
        pending.reserve(g_loaded_mods.size());
        for (const auto &entry : g_loaded_mods) {
            if (!entry.enabled && entry.plModEnable != nullptr) {
                pending.push_back({entry.modId, entry.path, entry.plModEnable});
            }
        }
    }

    std::string failures;
    for (const auto &call : pending) {
        const bool ok = call.fn();
        if (ok) {
            SetModEnabledState(call.path, true);
            __android_log_print(ANDROID_LOG_INFO, kLogTag, "Enabled %s", call.modId.c_str());
        } else {
            __android_log_print(ANDROID_LOG_WARN, kLogTag, "PLMod_Enable returned false for %s", call.modId.c_str());
            if (!failures.empty()) {
                failures += ", ";
            }
            failures += call.modId;
        }
    }

    if (failures.empty()) {
        return nullptr;
    }
    const std::string msg = "PLMod_Enable failed for: " + failures;
    return env->NewStringUTF(msg.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeDisableArm64Mods(
    JNIEnv *env,
    jclass) {
    std::vector<PendingLifecycleCall> pending;
    {
        std::lock_guard<std::mutex> lock(g_mods_mutex);
        pending.reserve(g_loaded_mods.size());
        for (auto it = g_loaded_mods.rbegin(); it != g_loaded_mods.rend(); ++it) {
            if (it->enabled && it->plModDisable != nullptr) {
                pending.push_back({it->modId, it->path, it->plModDisable});
            }
        }
    }

    std::string failures;
    for (const auto &call : pending) {
        const bool ok = call.fn();
        if (ok) {
            SetModEnabledState(call.path, false);
            __android_log_print(ANDROID_LOG_INFO, kLogTag, "Disabled %s", call.modId.c_str());
        } else {
            __android_log_print(ANDROID_LOG_WARN, kLogTag, "PLMod_Disable returned false for %s", call.modId.c_str());
            if (!failures.empty()) {
                failures += ", ";
            }
            failures += call.modId;
        }
    }

    if (failures.empty()) {
        return nullptr;
    }
    const std::string msg = "PLMod_Disable failed for: " + failures;
    return env->NewStringUTF(msg.c_str());
}
