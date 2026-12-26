package org.levimc.launcher.core.bridge;

import android.util.Log;

public final class ArmBridgeCoordinator {
    public enum Decision {
        IN_PROCESS,
        ARM64_BRIDGE,
        UNSUPPORTED
    }

    private static final String TAG = "ArmBridgeCoordinator";
    private static final Object SESSION_LOCK = new Object();

    private static Boolean sessionState;

    private ArmBridgeCoordinator() {
    }

    public static boolean needsArm64Bridge(int modAbi, boolean is64BitProcess) {
        return !is64BitProcess && modAbi == NativeModAbi.ABI_ARM64;
    }

    public static Decision decide(int modAbi, boolean is64BitProcess, boolean bridgeAvailable) {
        if (!needsArm64Bridge(modAbi, is64BitProcess)) {
            return Decision.IN_PROCESS;
        }
        return bridgeAvailable ? Decision.ARM64_BRIDGE : Decision.UNSUPPORTED;
    }

    public static Decision decideWithHost(int modAbi, boolean is64BitProcess) {
        if (!needsArm64Bridge(modAbi, is64BitProcess)) {
            return Decision.IN_PROCESS;
        }
        synchronized (SESSION_LOCK) {
            if (sessionState == null) {
                String error = ArmBridge.connect(null);
                sessionState = Boolean.valueOf(error == null);
                if (error == null) {
                    Log.i(TAG, "Arm64 bridge host connected");
                } else {
                    Log.w(TAG, "Arm64 bridge host unavailable: " + error);
                }
            }
            return Boolean.TRUE.equals(sessionState) ? Decision.ARM64_BRIDGE : Decision.UNSUPPORTED;
        }
    }

    public static String sendLoadMod(String modId, String path) {
        synchronized (SESSION_LOCK) {
            if (!Boolean.TRUE.equals(sessionState)) {
                return "Arm64 bridge session is not connected";
            }
            String error = ArmBridge.sendLoadMod(modId, path);
            if (error != null) {
                sessionState = null;
            }
            return error;
        }
    }

    public static void closeSession() {
        synchronized (SESSION_LOCK) {
            if (Boolean.TRUE.equals(sessionState)) {
                ArmBridge.disconnect();
            }
            sessionState = null;
        }
    }
}
