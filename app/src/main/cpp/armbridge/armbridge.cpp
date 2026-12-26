#include <jni.h>

#include "elf_abi.h"
#include "protocol.h"

extern "C" JNIEXPORT jint JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeDetectModAbi(
    JNIEnv *env,
    jclass,
    jstring jpath) {
    if (env == nullptr || jpath == nullptr) {
        return static_cast<jint>(levi::armbridge::ModAbi::Invalid);
    }

    const char *path = env->GetStringUTFChars(jpath, nullptr);
    if (path == nullptr) {
        return static_cast<jint>(levi::armbridge::ModAbi::Invalid);
    }

    const levi::armbridge::ModAbi abi = levi::armbridge::DetectElfAbi(path);
    env->ReleaseStringUTFChars(jpath, path);
    return static_cast<jint>(abi);
}

extern "C" JNIEXPORT jint JNICALL
Java_org_levimc_launcher_core_bridge_ArmBridge_nativeBridgeRole(
    JNIEnv *,
    jclass) {
#if defined(__aarch64__)
    return levi::armbridge::kBridgeRoleHostArm64;
#elif defined(__arm__)
    return levi::armbridge::kBridgeRoleClientArm32;
#else
    return levi::armbridge::kBridgeRoleUnknown;
#endif
}
