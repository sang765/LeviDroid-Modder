package org.levimc.launcher.core.bridge;

import android.util.Log;

import androidx.annotation.Keep;

@Keep
public final class ArmBridge {
    public static final int ROLE_UNKNOWN = 0;
    public static final int ROLE_ARM64_HOST = 1;
    public static final int ROLE_ARM32_CLIENT = 2;

    private static final String TAG = "ArmBridge";
    private static final String LIBRARY_NAME = "armbridge";

    private static volatile boolean loadAttempted;
    private static volatile boolean libraryAvailable;

    private ArmBridge() {
    }

    public static synchronized boolean ensureLibraryLoaded() {
        if (loadAttempted) {
            return libraryAvailable;
        }
        loadAttempted = true;
        try {
            System.loadLibrary(LIBRARY_NAME);
            libraryAvailable = true;
            Log.i(TAG, "libarmbridge.so loaded, role " + bridgeRole());
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            libraryAvailable = false;
            Log.w(TAG, "libarmbridge.so unavailable: " + describe(error));
        }
        return libraryAvailable;
    }

    public static int detectModAbi(String path) {
        if (!ensureLibraryLoaded()) {
            return NativeModAbi.ABI_INVALID;
        }
        try {
            return nativeDetectModAbi(path);
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            Log.w(TAG, "nativeDetectModAbi failed: " + describe(error));
            return NativeModAbi.ABI_INVALID;
        }
    }

    public static int bridgeRole() {
        if (!ensureLibraryLoaded()) {
            return ROLE_UNKNOWN;
        }
        try {
            return nativeBridgeRole();
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            Log.w(TAG, "nativeBridgeRole failed: " + describe(error));
            return ROLE_UNKNOWN;
        }
    }

    public static String loadArm64Mod(String modId, String path) {
        if (!ensureLibraryLoaded()) {
            return "libarmbridge.so is not available";
        }
        try {
            return nativeLoadArm64Mod(modId, path);
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            return describe(error);
        }
    }

    public static String enableArm64Mods() {
        if (!ensureLibraryLoaded()) {
            return "libarmbridge.so is not available";
        }
        try {
            return nativeEnableArm64Mods();
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            return describe(error);
        }
    }

    public static String disableArm64Mods() {
        if (!ensureLibraryLoaded()) {
            return "libarmbridge.so is not available";
        }
        try {
            return nativeDisableArm64Mods();
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            return describe(error);
        }
    }

    public static String connect(String socketName) {
        if (!ensureLibraryLoaded()) {
            return "libarmbridge.so is not available";
        }
        try {
            return nativeConnect(socketName);
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            return describe(error);
        }
    }

    public static String sendLoadMod(String modId, String path) {
        if (!ensureLibraryLoaded()) {
            return "libarmbridge.so is not available";
        }
        try {
            return nativeSendLoadMod(modId, path);
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            return describe(error);
        }
    }

    public static void disconnect() {
        if (!ensureLibraryLoaded()) {
            return;
        }
        try {
            nativeDisconnect();
        } catch (UnsatisfiedLinkError | RuntimeException error) {
            Log.w(TAG, "nativeDisconnect failed: " + describe(error));
        }
    }

    private static String describe(Throwable error) {
        return error.getMessage() != null ? error.getMessage() : error.getClass().getSimpleName();
    }

    private static native int nativeDetectModAbi(String path);

    private static native int nativeBridgeRole();

    private static native String nativeLoadArm64Mod(String modId, String path);

    private static native String nativeEnableArm64Mods();

    private static native String nativeDisableArm64Mods();

    private static native String nativeConnect(String socketName);

    private static native String nativeSendLoadMod(String modId, String path);

    private static native void nativeDisconnect();
}
