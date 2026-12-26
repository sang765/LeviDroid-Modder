# armeabi-v7a to arm64-v8a LeviLamina native bridge

## Problem

LeviLamina native mods shipped for `arm64-v8a` are 64-bit ELF shared objects
(`EI_CLASS = ELFCLASS64`, `e_machine = EM_AARCH64 = 183`). Android's `dlopen`
cannot load them into a 32-bit (`armeabi-v7a`) process, and a 32-bit
`libminecraftpe.so` cannot be hooked by 64-bit machine code in the same address
space. Calling `System.load()` on an arm64 mod from the 32-bit launcher fails
with `dlopen failed: ... unexpected e_machine: 183` (or `wrong ELF class:
ELFCLASS64`).

## Hardware limit

An `armeabi-v7a`-only CPU cannot execute AArch64 instructions under any
software bridge in this repository. The bridge described here requires a
64-bit-capable device (Build.SUPPORTED_64_BIT_ABIS contains `arm64-v8a`)
running the launcher as a 32-bit process. On such a device, installing the
`-arm64-v8a` APK remains the simplest and recommended way to play arm64
LeviLamina mods, because it runs the game and the loader in one 64-bit
process. The bridge exists so a 32-bit launcher can detect, classify, and
hand off arm64 mods instead of crashing on an opaque `dlopen` error, and so a
64-bit host process can load them over a local channel.

## Components

| Path | Role |
|---|---|
| `app/src/main/cpp/armbridge/protocol.h` | Shared wire protocol constants and frame header |
| `app/src/main/cpp/armbridge/elf_abi.h`, `elf_abi.cpp` | ELF header ABI classifier |
| `app/src/main/cpp/armbridge/armbridge.cpp` | Shared JNI entry points present in both ABIs |
| `app/src/main/cpp/armbridge/bridge_host.cpp` | arm64-v8a host implementation (`libarmbridge.so`) |
| `app/src/main/cpp/armbridge/bridge_client.cpp` | armeabi-v7a client implementation (`libarmbridge.so`) |
| `app/build.gradle` | Stages the CMake arm64 `libarmbridge.so` as `assets/arm64-v8a/libarmbridge.so` |
| `app/src/main/java/org/levimc/launcher/core/bridge/` | `NativeModAbi`, `ArmBridge`, `ArmBridgeCoordinator` |
| `app/src/main/java/org/levimc/launcher/core/mods/ModNativeLoader.java` | Classifies enabled mods before loading |

Both ABIs produce a library named `libarmbridge.so`. The arm64-v8a split ships
it as a normal `jniLibs` entry; `stageArm64BridgeAsset` also copies the CMake
arm64 output into the generated assets directory so the `-armeabi-v7a` and
`-universal` APKs carry `assets/arm64-v8a/libarmbridge.so` for extraction by a
32-bit launcher. Existing `gxcoreBundle` staging is independent of this asset.

## ELF ABI classification

`DetectElfAbi(path)` and `DetectElfAbiFromMemory(data, size)` read the ELF
identification bytes and machine field:

- `0` (`Invalid`): not an ELF file, truncated header, or unreadable file
- `1` (`Arm32`): `ELFCLASS32` + `EM_ARM` (40)
- `2` (`Arm64`): `ELFCLASS64` + `EM_AARCH64` (183)
- `3` (`Other`): any other class or architecture

`org.levimc.launcher.core.bridge.NativeModAbi.detect(File)` mirrors this
classification in pure Java so it can be used before `System.load` and
unit-tested without native libraries. `ArmBridge.nativeBridgeRole()` reports
`1` for the arm64 host build and `2` for the arm32 client build.

## Wire protocol

The client and host talk over an `AF_UNIX` `SOCK_STREAM` socket named
`levi-armbridge-<uid>-<profile>` (abstract namespace on Linux).

Every frame starts with a 16-byte little-endian header:

```text
struct BridgeFrameHeader {
    uint32_t magic;        // 0x4C564252 ("LVBR")
    uint32_t type;         // BridgeMessageType
    uint32_t request_id;   // echoed in Result
    uint32_t payload_size; // bytes following this header
};
```

Message types:

| Value | Name | Direction | Payload |
|---|---|---|---|
| 1 | `Hello` | client -> host | protocol version (uint32) |
| 2 | `LoadMod` | client -> host | mod id and `.so` path |
| 3 | `EnableMods` | client -> host | empty |
| 4 | `DisableMods` | client -> host | empty |
| 5 | `Log` | host -> client | UTF-8 diagnostic line |
| 6 | `Result` | host -> client | status code and UTF-8 detail |
| 7 | `Bye` | either | empty |

Frames are read fully before dispatch; short reads, oversized payloads, and
wrong magic are rejected rather than leaving a partial frame on the stream.

## Launch flow

1. `ModNativeLoader.loadEnabledSoMods` calls `NativeModAbi.detect` on each
   enabled mod's entry `.so` before `System.load`.
2. On a 32-bit launcher process, `Arm32` mods follow the unchanged in-process
   `System.load` and `libpreloader.so` lifecycle path.
3. `Arm64` mods on a 32-bit process are handled by `ArmBridgeCoordinator`:
   if `Build.SUPPORTED_64_BIT_ABIS` includes `arm64-v8a` and a 64-bit host
   channel is available, the mod path is sent as a `LoadMod` frame;
   otherwise the mod is skipped with an actionable message pointing to the
   arm64-v8a launcher, instead of failing with a raw `ELFCLASS64` error.
4. In a 64-bit process, `ArmBridge.nativeLoadArm64Mod` re-checks the ELF ABI,
   `dlopen`s the library with `RTLD_NOW | RTLD_GLOBAL`, and records the
   `PLMod_Load`, `PLMod_Enable`, `PLMod_Disable`, `PLMod_Unload`, and
   `LeviMod_Load` symbols for lifecycle dispatch. Loading a non-Arm64 ELF is
   rejected before `dlopen`.

## Deployment caveats

Android restricts `untrusted_app` processes from exec'ing
`/system/bin/app_process64` on many releases, so an armeabi-v7a APK cannot
reliably spawn an arbitrary 64-bit process by itself. The supported 64-bit
host today is the arm64-v8a launcher APK (or a companion arm64 helper
installed alongside it), which already runs the game and `libpreloader.so` in
one 64-bit process. Bridging a full 64-bit Minecraft runtime out of a
32-bit-only APK requires shipping or installing that arm64 runtime as well;
`libarmbridge.so` alone cannot translate machine code.
