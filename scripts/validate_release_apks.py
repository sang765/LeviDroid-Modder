import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
from collections import Counter

ABI_MACHINE = {"arm64-v8a": 0xB7, "armeabi-v7a": 0x28}
ABI_CLASS = {"arm64-v8a": 2, "armeabi-v7a": 1}
CORE_LIBS = (
    "libpreloader.so",
    "libloghook.so",
    "libprocname.so",
    "libleviworld.so",
    "libHttpClient.Android.so",
    "libPlayFabMultiplayer.so",
)
EXPECTED_ABIS = {
    "universal": {"arm64-v8a", "armeabi-v7a"},
    "arm64-v8a": {"arm64-v8a"},
    "armeabi-v7a": {"armeabi-v7a"},
}
MAESDK_STUB_ABIS = {"armeabi-v7a"}
REQUIRED_ENTRIES = ("resources.arsc", "AndroidManifest.xml")


def fail(errors, message):
    errors.append(message)


def run(command):
    return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def default_tool(name):
    android_home = os.environ.get("ANDROID_HOME")
    candidates = []
    if android_home:
        candidates.append(os.path.join(android_home, "build-tools", "35.0.0", name))
    candidates.append(name)
    for candidate in candidates:
        if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
            return candidate
    return None


def elf_report(data, abi):
    if len(data) < 52 or data[:4] != b"\x7fELF":
        return False, "not an ELF file"
    elf_class = data[4]
    encoding = data[5]
    if elf_class not in (1, 2):
        return False, "unknown ELF class"
    if encoding not in (1, 2):
        return False, "unknown ELF encoding"
    endian = "<" if encoding == 1 else ">"
    if elf_class == 2:
        e_type, e_machine, e_version = struct.unpack_from(endian + "HHI", data, 16)
        e_phoff = struct.unpack_from(endian + "Q", data, 32)[0]
        e_ehsize, e_phentsize, e_phnum = struct.unpack_from(endian + "HHH", data, 52)
        program_size = 56
    else:
        e_type, e_machine, e_version = struct.unpack_from(endian + "HHI", data, 16)
        e_phoff = struct.unpack_from(endian + "I", data, 28)[0]
        e_ehsize, e_phentsize, e_phnum = struct.unpack_from(endian + "HHH", data, 40)
        program_size = 32
    if e_type != 3:
        return False, f"ELF type {e_type} is not ET_DYN"
    if e_machine != ABI_MACHINE[abi]:
        return False, f"ELF machine 0x{e_machine:x} does not match {abi}"
    if elf_class != ABI_CLASS[abi]:
        return False, f"ELF class {elf_class} does not match {abi}"
    if e_version != 1:
        return False, f"ELF version {e_version} is not 1"
    if e_ehsize != (64 if elf_class == 2 else 52):
        return False, "invalid ELF header size"
    if e_phentsize != program_size:
        return False, "invalid program header entry size"
    if e_phnum == 0:
        return False, "ELF has no program headers"
    if e_phoff + e_phnum * program_size > len(data):
        return False, "program header table outside file"
    table = data[e_phoff:e_phoff + e_phnum * program_size]
    has_load = False
    has_exec = False
    for index in range(e_phnum):
        offset = index * program_size
        p_type = struct.unpack_from(endian + "I", table, offset)[0]
        if p_type == 1:
            has_load = True
            if elf_class == 2:
                p_flags = struct.unpack_from(endian + "I", table, offset + 4)[0]
            else:
                p_flags = struct.unpack_from(endian + "I", table, offset + 24)[0]
            if p_flags & 1:
                has_exec = True
    if not has_load:
        return False, "no PT_LOAD segment"
    if not has_exec:
        return False, "no executable PT_LOAD segment"
    return True, ""


def apk_kind(path):
    name = os.path.basename(path)
    if "universal" in name:
        return "universal"
    if "arm64-v8a" in name:
        return "arm64-v8a"
    if "armeabi-v7a" in name:
        return "armeabi-v7a"
    return None


def _axml_strings(data, chunk_start):
    header_size = int.from_bytes(data[chunk_start + 2:chunk_start + 4], "little")
    string_count = int.from_bytes(data[chunk_start + 8:chunk_start + 12], "little")
    flags = int.from_bytes(data[chunk_start + 16:chunk_start + 20], "little")
    strings_start = int.from_bytes(data[chunk_start + 20:chunk_start + 24], "little")
    offsets = chunk_start + header_size
    strings_data = chunk_start + strings_start
    utf8 = bool(flags & 0x100)
    strings = []
    for index in range(string_count):
        relative = int.from_bytes(
            data[offsets + index * 4:offsets + index * 4 + 4], "little"
        )
        start = strings_data + relative
        if utf8:
            end = data.index(b"\x00", start)
            strings.append(data[start:end].decode("utf-8", "replace"))
        else:
            length = int.from_bytes(data[start:start + 2], "little")
            end = start + 2 + length * 2
            raw = data[start + 2:end]
            if raw.endswith(b"\x00\x00"):
                raw = raw[:-2]
            strings.append(raw.decode("utf-16-le", "replace"))
    return strings


def read_manifest_sdk(path):
    with zipfile.ZipFile(path) as archive:
        try:
            data = archive.read("AndroidManifest.xml")
        except KeyError:
            return None, None
    offset = 0
    strings = None
    min_sdk = None
    target_sdk = None
    while offset + 8 <= len(data):
        chunk_type = int.from_bytes(data[offset:offset + 2], "little")
        header_size = int.from_bytes(data[offset + 2:offset + 4], "little")
        size = int.from_bytes(data[offset + 4:offset + 8], "little")
        if size < 8 or offset + size > len(data):
            break
        if chunk_type == 0x0001:
            strings = _axml_strings(data, offset)
        elif chunk_type == 0x0102 and strings is not None:
            attribute_size = int.from_bytes(data[offset + 26:offset + 28], "little")
            attribute_count = int.from_bytes(data[offset + 28:offset + 32], "little") & 0xFFFF
            attribute_base = offset + 36
            for index in range(attribute_count):
                attribute = attribute_base + index * attribute_size
                attr_name = int.from_bytes(data[attribute + 4:attribute + 8], "little")
                data0 = data[attribute + 15]
                data1 = int.from_bytes(data[attribute + 16:attribute + 20], "little")
                name = strings[attr_name] if attr_name < len(strings) else ""
                if name in ("minSdkVersion", "targetSdkVersion"):
                    value = data1 if data0 == 0x10 else None
                    if name == "minSdkVersion":
                        min_sdk = value
                    else:
                        target_sdk = value
        offset += header_size if chunk_type == 0x0003 else size
    return min_sdk, target_sdk


def read_badging(path, aapt2):
    if aapt2 is None:
        return None, "aapt2 is not available"
    result = run([aapt2, "dump", "badging", path])
    if result.returncode != 0:
        return None, result.stdout.strip() or "aapt2 dump badging failed"
    text = result.stdout
    package = re.search(
        r"package: name='([^']+)' versionCode='(\d+)' versionName='([^']+)'", text
    )
    if package is None:
        return None, "could not parse package/version from aapt2 output"
    sdk = re.search(r"sdkVersion:'([^']+)'", text)
    target = re.search(r"targetSdkVersion:'([^']+)'", text)
    if sdk is None or target is None:
        manifest_sdk, manifest_target = read_manifest_sdk(path)
        if sdk is None and manifest_sdk is not None:
            sdk = re.search(r"(\d+)", str(manifest_sdk))
        if target is None and manifest_target is not None:
            target = re.search(r"(\d+)", str(manifest_target))
    if sdk is None or target is None:
        return None, "aapt2 did not report minSdkVersion/targetSdkVersion and the APK manifest could not be parsed"
    native = re.search(r"native-code: (.+)$", text, re.MULTILINE)
    abis = set(re.findall(r"'([^']+)'", native.group(1))) if native else set()
    return {
        "package": package.group(1),
        "versionCode": int(package.group(2)),
        "versionName": package.group(3),
        "sdk": sdk.group(1) if sdk else None,
        "target": target.group(1) if target else None,
        "abis": abis,
    }, None


def validate_apk(path, args, errors, full):
    kind = apk_kind(path)
    if kind is None:
        fail(errors, f"{path}: cannot determine the ABI from the file name")
        return None
    expected = EXPECTED_ABIS[kind]
    try:
        archive = zipfile.ZipFile(path)
    except (OSError, zipfile.BadZipFile) as error:
        fail(errors, f"{path}: cannot open APK: {error}")
        return None
    broken = archive.testzip()
    if broken is not None:
        fail(errors, f"{path}: ZIP CRC failure in {broken}")
    names = archive.namelist()
    duplicates = [name for name, count in Counter(names).items() if count > 1]
    if duplicates:
        fail(errors, f"{path}: duplicate entries: {', '.join(duplicates[:5])}")
    for entry in REQUIRED_ENTRIES:
        if entry not in names:
            fail(errors, f"{path}: missing required entry {entry}")
    if not any(name.startswith("classes") and name.endswith(".dex") for name in names):
        fail(errors, f"{path}: missing classes.dex")
    lib_entries = [name for name in names if name.startswith("lib/") and name.endswith(".so")]
    lib_dirs = {name.split("/")[1] for name in lib_entries if len(name.split("/")) >= 3}
    if lib_dirs != expected:
        missing = sorted(expected - lib_dirs)
        unexpected = sorted(lib_dirs - expected)
        details = []
        if missing:
            details.append(f"missing ABI(s) {', '.join(missing)}")
        if unexpected:
            details.append(f"unexpected ABI(s) {', '.join(unexpected)}")
        fail(errors, f"{path}: " + "; ".join(details))
    for entry in lib_entries:
        parts = entry.split("/")
        abi = parts[1]
        if abi not in ABI_MACHINE:
            fail(errors, f"{path}: unexpected native ABI directory {abi}")
            continue
        ok, reason = elf_report(archive.read(entry), abi)
        if not ok:
            fail(errors, f"{path}: {entry}: {reason}")
    for abi in expected:
        for library in CORE_LIBS:
            if f"lib/{abi}/{library}" not in names:
                fail(errors, f"{path}: missing core native library lib/{abi}/{library}")
        if (abi in MAESDK_STUB_ABIS) != (f"lib/{abi}/libmaesdk.so" in names):
            fail(errors, f"{path}: lib/{abi}/libmaesdk.so presence does not match {abi}")
    meta, error = read_badging(path, args.aapt2)
    if error is not None:
        fail(errors, f"{path}: {error}")
        return None
    if meta["package"] != args.package:
        fail(errors, f"{path}: package {meta['package']} is not {args.package}")
    if meta["abis"] != expected:
        fail(errors, f"{path}: native-code {sorted(meta['abis'])} does not match {sorted(expected)}")
    if meta["sdk"] is None or meta["target"] is None:
        fail(errors, f"{path}: aapt2 did not report minSdkVersion/targetSdkVersion")
    if full and not args.skip_signature:
        if args.apksigner is None:
            fail(errors, f"{path}: apksigner is not available for signature verification")
        else:
            result = run([args.apksigner, "verify", "--verbose", path])
            if result.returncode != 0:
                fail(errors, f"{path}: apksigner verify failed: {result.stdout.strip()}")
            else:
                schemes = {}
                for scheme in ("1", "2", "3"):
                    match = re.search(
                        rf"Verified using v{scheme} scheme[^\n]*?:\s*(true|false)",
                        result.stdout,
                    )
                    schemes[scheme] = bool(match and match.group(1).lower() == "true")
                if not (schemes.get("2") or schemes.get("3")):
                    fail(
                        errors,
                        f"{path}: no verifiable v2/v3 signature "
                        f"(v1={schemes.get('1')}, v2={schemes.get('2')}, v3={schemes.get('3')})",
                    )
    if full and not args.skip_signature:
        if args.zipalign is None:
            fail(errors, f"{path}: zipalign is not available for alignment verification")
        else:
            result = run([args.zipalign, "-c", "-p", "4", path])
            if result.returncode != 0:
                fail(errors, f"{path}: zipalign -c -p 4 failed: {result.stdout.strip()}")
    return {"path": path, "kind": kind, "zip": archive, "meta": meta}


def compare_release(apks, errors):
    if set(apks) != set(EXPECTED_ABIS):
        fail(errors, "expected universal, arm64-v8a and armeabi-v7a APKs")
        return
    metas = {kind: apks[kind]["meta"] for kind in apks}
    first = next(iter(metas.values()))
    for kind, meta in metas.items():
        if meta["package"] != first["package"]:
            fail(errors, f"{kind}: package differs from the universal APK")
        if meta["versionCode"] != first["versionCode"]:
            fail(errors, f"{kind}: versionCode differs from the universal APK")
        if meta["versionName"] != first["versionName"]:
            fail(errors, f"{kind}: versionName differs from the universal APK")
    universal = apks["universal"]["zip"]
    for kind in ("arm64-v8a", "armeabi-v7a"):
        standalone = apks[kind]["zip"]
        universal_libs = {
            name: sha256(universal.read(name))
            for name in universal.namelist()
            if name.startswith(f"lib/{kind}/")
        }
        standalone_libs = {
            name: sha256(standalone.read(name))
            for name in standalone.namelist()
            if name.startswith(f"lib/{kind}/")
        }
        if universal_libs != standalone_libs:
            fail(errors, f"universal and standalone {kind} contain different native libraries")
        universal_rest = {
            name: sha256(universal.read(name))
            for name in universal.namelist()
            if not name.startswith("lib/") and not name.startswith("META-INF/")
        }
        standalone_rest = {
            name: sha256(standalone.read(name))
            for name in standalone.namelist()
            if not name.startswith("lib/") and not name.startswith("META-INF/")
        }
        if universal_rest != standalone_rest:
            fail(errors, f"universal and standalone {kind} differ outside lib/ and META-INF/")


def main():
    parser = argparse.ArgumentParser(
        description="Validate LLAM release APKs before publishing."
    )
    parser.add_argument("apks", nargs="+")
    parser.add_argument("--unsigned", action="store_true")
    parser.add_argument("--skip-signature", action="store_true")
    parser.add_argument("--aapt2", default=None)
    parser.add_argument("--apksigner", default=None)
    parser.add_argument("--zipalign", default=None)
    parser.add_argument("--package", default="io.github.sang765.llam")
    args = parser.parse_args()
    if args.aapt2 is None:
        args.aapt2 = default_tool("aapt2")
    if args.apksigner is None:
        args.apksigner = default_tool("apksigner")
    if args.zipalign is None:
        args.zipalign = default_tool("zipalign")
    full = not args.unsigned
    errors = []
    apks = {}
    for path in args.apks:
        result = validate_apk(path, args, errors, full)
        if result is not None:
            apks[result["kind"]] = result
    if len(apks) != 3:
        fail(errors, "expected universal, arm64-v8a and armeabi-v7a APKs")
    else:
        compare_release(apks, errors)
    if errors:
        for error in errors:
            print(f"FAIL: {error}", file=sys.stderr)
        print(f"Validation failed with {len(errors)} error(s).", file=sys.stderr)
        return 1
    for kind in ("universal", "arm64-v8a", "armeabi-v7a"):
        if kind in apks:
            meta = apks[kind]["meta"]
            print(
                f"OK {kind}: {apks[kind]['path']} "
                f"({meta['versionName']} / {meta['versionCode']}, "
                f"minSdk {meta['sdk']}, targetSdk {meta['target']})"
            )
    print(f"Validated {len(apks)} APK(s).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
