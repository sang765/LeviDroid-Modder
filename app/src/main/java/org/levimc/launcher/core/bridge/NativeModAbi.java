package org.levimc.launcher.core.bridge;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;

public final class NativeModAbi {
    public static final int ABI_INVALID = 0;
    public static final int ABI_ARM32 = 1;
    public static final int ABI_ARM64 = 2;
    public static final int ABI_OTHER = 3;

    private static final int HEADER_SIZE = 20;
    private static final int EI_CLASS_INDEX = 4;
    private static final int EI_DATA_INDEX = 5;
    private static final int E_MACHINE_OFFSET = 18;
    private static final int ELFCLASS32 = 1;
    private static final int ELFCLASS64 = 2;
    private static final int ELFDATA2LSB = 1;
    private static final int ELFDATA2MSB = 2;
    private static final int EM_ARM = 40;
    private static final int EM_AARCH64 = 183;

    private NativeModAbi() {
    }

    public static int detect(File file) {
        if (file == null || !file.isFile()) {
            return ABI_INVALID;
        }
        byte[] header = new byte[HEADER_SIZE];
        int read = 0;
        try (InputStream in = new FileInputStream(file)) {
            while (read < HEADER_SIZE) {
                int chunk = in.read(header, read, HEADER_SIZE - read);
                if (chunk < 0) {
                    return ABI_INVALID;
                }
                read += chunk;
            }
        } catch (IOException | RuntimeException error) {
            return ABI_INVALID;
        }
        if ((header[0] & 0xFF) != 0x7F
                || header[1] != 'E'
                || header[2] != 'L'
                || header[3] != 'F') {
            return ABI_INVALID;
        }
        int eiClass = header[EI_CLASS_INDEX] & 0xFF;
        int eiData = header[EI_DATA_INDEX] & 0xFF;
        boolean bigEndian = eiData == ELFDATA2MSB;
        if (!bigEndian && eiData != ELFDATA2LSB) {
            return ABI_INVALID;
        }
        int machine = readUnsignedShort(header, E_MACHINE_OFFSET, bigEndian);
        if (eiClass == ELFCLASS32 && machine == EM_ARM) {
            return ABI_ARM32;
        }
        if (eiClass == ELFCLASS64 && machine == EM_AARCH64) {
            return ABI_ARM64;
        }
        return ABI_OTHER;
    }

    public static String abiName(int abi) {
        switch (abi) {
            case ABI_ARM32:
                return "armeabi-v7a";
            case ABI_ARM64:
                return "arm64-v8a";
            case ABI_OTHER:
                return "other";
            default:
                return "invalid";
        }
    }

    private static int readUnsignedShort(byte[] data, int offset, boolean bigEndian) {
        int first = data[offset] & 0xFF;
        int second = data[offset + 1] & 0xFF;
        return bigEndian ? (first << 8) | second : (second << 8) | first;
    }
}
