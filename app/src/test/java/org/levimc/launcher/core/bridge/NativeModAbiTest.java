package org.levimc.launcher.core.bridge;

import static org.junit.Assert.assertEquals;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;

public class NativeModAbiTest {
    private File tempDirectory;

    @Before
    public void createTempDirectory() throws IOException {
        tempDirectory = Files.createTempDirectory("native-mod-abi-test").toFile();
    }

    @After
    public void deleteTempDirectory() {
        File[] children = tempDirectory.listFiles();
        if (children != null) {
            for (File child : children) {
                child.delete();
            }
        }
        tempDirectory.delete();
    }

    @Test
    public void detectsArm64LeviLaminaMod() throws IOException {
        File mod = writeElf(ELFCLASS64, ELFDATA2LSB, EM_AARCH64);
        assertEquals(NativeModAbi.ABI_ARM64, NativeModAbi.detect(mod));
    }

    @Test
    public void detectsArm32Mod() throws IOException {
        File mod = writeElf(ELFCLASS32, ELFDATA2LSB, EM_ARM);
        assertEquals(NativeModAbi.ABI_ARM32, NativeModAbi.detect(mod));
    }

    @Test
    public void detectsBigEndianArm32Mod() throws IOException {
        File mod = writeElf(ELFCLASS32, ELFDATA2MSB, EM_ARM);
        assertEquals(NativeModAbi.ABI_ARM32, NativeModAbi.detect(mod));
    }

    @Test
    public void classifiesArmMachineWithMismatchedClassAsOther() throws IOException {
        File mod = writeElf(ELFCLASS64, ELFDATA2LSB, EM_ARM);
        assertEquals(NativeModAbi.ABI_OTHER, NativeModAbi.detect(mod));
    }

    @Test
    public void classifiesNonArmMachineAsOther() throws IOException {
        File mod = writeElf(ELFCLASS64, ELFDATA2LSB, EM_X86_64);
        assertEquals(NativeModAbi.ABI_OTHER, NativeModAbi.detect(mod));
    }

    @Test
    public void classifiesUnknownEndiannessAsOther() throws IOException {
        File mod = writeElf(ELFCLASS32, 7, EM_ARM);
        assertEquals(NativeModAbi.ABI_OTHER, NativeModAbi.detect(mod));
    }

    @Test
    public void rejectsNonElfFile() throws IOException {
        File mod = new File(tempDirectory, "not-elf.so");
        try (FileOutputStream out = new FileOutputStream(mod)) {
            out.write(new byte[]{0x7F, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'});
        }
        assertEquals(NativeModAbi.ABI_INVALID, NativeModAbi.detect(mod));
    }

    @Test
    public void rejectsTruncatedHeader() throws IOException {
        File mod = new File(tempDirectory, "truncated.so");
        try (FileOutputStream out = new FileOutputStream(mod)) {
            out.write(new byte[]{0x7F, 'E', 'L', 'F', ELFCLASS64, ELFDATA2LSB, 1});
        }
        assertEquals(NativeModAbi.ABI_INVALID, NativeModAbi.detect(mod));
    }

    @Test
    public void rejectsMissingFile() {
        assertEquals(NativeModAbi.ABI_INVALID,
                NativeModAbi.detect(new File(tempDirectory, "missing.so")));
    }

    @Test
    public void rejectsDirectoryAndNull() {
        assertEquals(NativeModAbi.ABI_INVALID, NativeModAbi.detect(tempDirectory));
        assertEquals(NativeModAbi.ABI_INVALID, NativeModAbi.detect(null));
    }

    @Test
    public void abiNameMirrorsEnumValues() {
        assertEquals("invalid", NativeModAbi.abiName(NativeModAbi.ABI_INVALID));
        assertEquals("armeabi-v7a", NativeModAbi.abiName(NativeModAbi.ABI_ARM32));
        assertEquals("arm64-v8a", NativeModAbi.abiName(NativeModAbi.ABI_ARM64));
        assertEquals("other", NativeModAbi.abiName(NativeModAbi.ABI_OTHER));
        assertEquals("invalid", NativeModAbi.abiName(99));
    }

    private static final int ELFCLASS32 = 1;
    private static final int ELFCLASS64 = 2;
    private static final int ELFDATA2LSB = 1;
    private static final int ELFDATA2MSB = 2;
    private static final int EM_ARM = 40;
    private static final int EM_AARCH64 = 183;
    private static final int EM_X86_64 = 62;

    private File writeElf(int eiClass, int eiData, int machine) throws IOException {
        File mod = new File(tempDirectory, "mod-" + eiClass + "-" + eiData + "-" + machine + ".so");
        byte[] header = new byte[64];
        header[0] = 0x7F;
        header[1] = 'E';
        header[2] = 'L';
        header[3] = 'F';
        header[4] = (byte) eiClass;
        header[5] = (byte) eiData;
        header[6] = 1;
        header[16] = 3;
        header[18] = (byte) (eiData == ELFDATA2MSB ? (machine >> 8) : machine);
        header[19] = (byte) (eiData == ELFDATA2MSB ? machine : (machine >> 8));
        try (FileOutputStream out = new FileOutputStream(mod)) {
            out.write(header);
        }
        return mod;
    }
}
