"""Check the Play bundle, Android APKs and their packaged native code (no device required)."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile


PACKAGE = "net.nemesispact.nativegame"
ABIS = {"arm64-v8a": 183, "x86_64": 62}  # EM_AARCH64, EM_X86_64
PAGE = 16 * 1024
ANDROID = "{http://schemas.android.com/apk/res/android}"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(*command, expect_success=True):
    proc = subprocess.run(command, capture_output=True, encoding="utf-8", errors="replace")
    if (proc.returncode == 0) != expect_success:
        raise ValueError(f"Unexpected exit code {proc.returncode} from {command[0]}\n"
                         f"{proc.stdout[-1000:]}\n{proc.stderr[-1000:]}")
    return proc.stdout if expect_success else proc.stdout + proc.stderr


def verify_elf(name, data, abi):
    require(data[:6] == b"\x7fELF\x02\x01", f"{name}: expected little-endian ELF64")
    require(struct.unpack_from("<H", data, 18)[0] == ABIS[abi], f"{name}: incorrect ABI")
    offset = struct.unpack_from("<Q", data, 32)[0]
    size, count = struct.unpack_from("<HH", data, 54)
    loads, writable, relro = [], [], []
    for index in range(count):
        tag, flags, pos, addr, _, _, mem, alignment = struct.unpack_from(
            "<IIQQQQQQ", data, offset + index * size)
        if tag == 1:  # PT_LOAD
            require(alignment >= PAGE and (addr - pos) % PAGE == 0, f"{name}: 16 KB LOAD")
            loads.append(alignment)
            if flags & 2:
                writable.append((addr, addr + mem))
        if tag == 0x6474E552:  # PT_GNU_RELRO
            relro.append(addr + mem)
    require(loads, f"{name}: missing PT_LOAD")
    for end in relro:
        # A RELRO end may be unaligned if padding separates it from writable data.
        boundary = (end + PAGE - 1) // PAGE * PAGE
        require(end == boundary or all(hi <= end or lo >= boundary for lo, hi in writable),
                f"{name}: RELRO would protect writable data on 16 KB devices")
    return {"sha256": hashlib.sha256(data).hexdigest(), "minLoadAlignment": min(loads)}


def check_activity_bridge(archive, prefix, tools):
    # A Java and native incremental build may each compile successfully while
    # disagreeing on the names looked up by JNI. Check the packaged binaries.
    source = (Path(__file__).resolve().parents[1] / "android/main.cpp").read_text(encoding="utf-8")
    expected = set(re.findall(r'GetMethodID\(\s*klass,\s*"(\w+)",\s*"([^"]+)"\s*\)', source))
    require(expected and len(expected) == source.count("GetMethodID("), "Unrecognized JNI lookup")
    declared, hashes = set(), {}
    with tempfile.TemporaryDirectory(prefix="pact-dex-") as work:
        # On Windows dexdump needs a standalone file. Debug APKs can put
        # PactActivity in classes2.dex even when the release uses one DEX.
        folder = "base/dex/" if prefix else ""
        for entry in archive.namelist():
            if not re.fullmatch(folder + r"classes\d*\.dex", entry):
                continue
            dex = Path(work) / Path(entry).name
            payload = archive.read(entry)
            hashes[dex.name] = hashlib.sha256(payload).hexdigest()
            if b"Lnet/nemesispact/nativegame/PactActivity;" in payload:
                dex.write_bytes(payload)
                dump = run(tools / "dexdump.exe", dex)
                declared.update(re.findall(r"\(in Lnet/nemesispact/nativegame/PactActivity;\)"
                                           r"\s+name\s*:\s*'([^']+)'\s+type\s*:\s*'([^']+)'", dump))
    require(expected <= declared, f"PactActivity is missing {sorted(expected - declared)}")
    for abi in ABIS:
        binary = archive.read(f"{prefix}lib/{abi}/libnemesis_pact.so")
        for method, descriptor in expected:
            require(method.encode() + b"\0" in binary and descriptor.encode() + b"\0" in binary,
                    f"{abi}: rebuild native library for PactActivity.{method}{descriptor}")
    return sorted(name + descriptor for name, descriptor in expected), hashes


def inspect_archive(path, tools):
    prefix = "base/" if path.suffix == ".aab" else ""
    libs = {}
    with zipfile.ZipFile(path) as archive:
        require(archive.testzip() is None, f"{path.name}: CRC failure")
        names = set(archive.namelist())
        require(len(names) == len(archive.infolist()), f"{path.name}: duplicate entries")
        jni, dex_hash = check_activity_bridge(archive, prefix, tools)
        for notice in ("Barlow-OFL.txt", "BIZUDPGothic-OFL.txt", "InstrumentSerif-OFL.txt",
                       "OpenXR-MIT.txt", "OpenXR-Apache-2.0.txt", "NOTICE.txt"):
            require(prefix + "assets/licenses/" + notice in names, f"{path.name}: missing {notice}")
        for name in sorted(names):
            if not name.startswith(prefix + "lib/") or not name.endswith(".so"):
                continue
            key = name[len(prefix):]
            abi = key.split("/")[1]
            require(abi in ABIS, f"{path.name}: unexpected ABI {abi}")
            libs[key] = verify_elf(name, archive.read(name), abi)
        for abi in ABIS:
            require(f"lib/{abi}/libnemesis_pact.so" in libs, f"{path.name}: missing game for {abi}")
            if prefix:
                symbols = f"BUNDLE-METADATA/com.android.tools.build.debugsymbols/{abi}/libnemesis_pact.so.sym"
                require(symbols in names and archive.getinfo(symbols).file_size > 0,
                        f"{path.name}: missing native symbol table for {abi}")
    return {"bytes": path.stat().st_size, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
            "libraries": libs, "jniMethods": jni, "classesDexSha256": dex_hash}


def verify_bundle(path, signed, java, bundletool, tools):
    cli = [java, "-Dfile.encoding=UTF-8", "-jar", bundletool]
    run(*cli, "validate", f"--bundle={path}")
    config = json.loads(run(*cli, "dump", "config", f"--bundle={path}"))
    native = config["optimizations"]["uncompressNativeLibraries"]
    require(native["enabled"] and native["alignment"] == "PAGE_ALIGNMENT_16K",
            f"{path.name}: bundletool does not request 16 KB APK alignment")
    manifest = ET.fromstring(run(*cli, "dump", "manifest", f"--bundle={path}", "--module=base"))
    app = manifest.find("application")
    sdk = manifest.find("uses-sdk")
    require(manifest.get("package") == PACKAGE and manifest.get(ANDROID + "versionName") == "1.4.0"
            and manifest.get(ANDROID + "versionCode") == "10400", "Incorrect bundle identity")
    require(sdk.get(ANDROID + "targetSdkVersion") == "36" and sdk.get(ANDROID + "minSdkVersion") == "26",
            "Incorrect bundle SDK levels")
    require(app.get(ANDROID + "icon") and app.get(ANDROID + "debuggable", "false") == "false",
            "Missing launcher icon or debuggable bundle")
    require(app.get(ANDROID + "allowBackup") == "false" and app.get(ANDROID + "dataExtractionRules")
            and app.get(ANDROID + "enableOnBackInvokedCallback") == "true",
            "Local save or Back navigation configuration missing")
    require(not any(node.tag.startswith("uses-permission") or node.tag == "queries" for node in manifest),
            "Unexpected permission or package query in phone bundle")
    with zipfile.ZipFile(path) as archive:
        has_signature = any(re.fullmatch(r"META-INF/[^/]+\.(RSA|DSA|EC)", name, re.I)
                            for name in archive.namelist())
        require(has_signature == signed, "Wrong AAB signing mode")
    if signed:
        verification = run(java.with_name("jarsigner.exe"), "-J-Duser.language=en", "-verify", path)
        require("jar verified." in verification and "unsigned entries" not in verification,
                "AAB signature does not cover the bundle")
    return {**inspect_archive(path, tools), "bundletoolValidated": True, "pageAlignment": native["alignment"],
            "signed": signed, "nativeSymbols": sorted(ABIS), "permissions": [], "targetSdk": 36}


def verify_apk(path, mode, java, tools):
    xr = mode == "xr"
    package, code, version, target = ((PACKAGE + ".xr", 3, "1.3.0-xr.3", 34) if xr else
                                      (PACKAGE, 10400, "1.4.0", 36))
    info = run(tools / "aapt2.exe", "dump", "badging", path)
    label = "NEMESIS PACT XR" if xr else "NEMESIS PACT"
    for field in (f"package: name='{package}'", f"versionCode='{code}'", f"versionName='{version}'",
                  f"application-label:'{label}'",
                  "minSdkVersion:'26'", f"targetSdkVersion:'{target}'",
                  f"launchable-activity: name='{PACKAGE}.PactActivity'", "android.hardware.vulkan.version"):
        require(field in info, f"{path.name}: missing {field}")
    require(("application-debuggable" in info) == xr, f"{path.name}: unexpected debuggable flag")
    perms = sorted(re.findall(r"uses-permission[^:]*: name='([^']+)'", info))
    if xr:
        require("android.permission.EYE_TRACKING_FINE" in perms and "android.software.xr.api.openxr" in info,
                f"{path.name}: lost headset features")
    else:
        tree = run(tools / "aapt2.exe", "dump", "xmltree", "--file", "AndroidManifest.xml", path)
        require(not perms and "E: queries" not in tree and "E: uses-permission" not in tree,
                f"{path.name}: unexpected package queries or permissions")
    run(tools / "zipalign.exe", "-c", "-P", "16", "4", path)
    signature = run(java, "-Duser.language=en", "-jar", tools / "lib/apksigner.jar",
                    "verify", "--print-certs", path, expect_success=mode != "unsigned")
    if mode == "unsigned":
        require("DOES NOT VERIFY" in signature, f"{path.name}: inconclusive unsigned APK check")
    else:
        require(("CN=Android Debug" in signature) == (mode in ("test", "xr")),
                f"{path.name}: wrong signing identity")
    return {**inspect_archive(path, tools), "zipalign16K": True, "signing": mode,
            "permissions": perms, "targetSdk": target}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--bundletool", type=Path, required=True)
    parser.add_argument("--signed", action="store_true")
    parser.add_argument("--xr", action="store_true")
    args = parser.parse_args()
    java = Path(os.environ["JAVA_HOME"]) / "bin/java.exe"
    tools = Path(os.environ["ANDROID_HOME"]) / "build-tools/36.0.0"
    mode = "signed" if args.signed else "unsigned"
    bundle = args.directory / f"NEMESIS-PACT-flat-release-{mode}.aab"
    report = {bundle.name: verify_bundle(bundle, args.signed, java, args.bundletool, tools)}
    apks = {bundle.with_suffix(".apk"): mode}
    if not args.signed:
        apks[args.directory / "NEMESIS-PACT-flat.apk"] = "test"
    if args.xr:
        apks[args.directory / "NEMESIS-PACT-xr.apk"] = "xr"
    for path, role in apks.items():
        report[path.name] = verify_apk(path, role, java, tools)
        if role != "xr":
            for key in ("libraries", "classesDexSha256"):
                require(report[path.name][key] == report[bundle.name][key],
                        f"{path.name}: {key} differs from AAB")
    result = {"versionName": "1.4.0", "versionCode": 10400, "bundletool":
              run(java, "-jar", args.bundletool, "version").strip(), "packages": report}
    (args.directory / f"android-{mode}-verification.json").write_text(
        json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"Verified {len(report)} Android packages. Native ELF, 16 KB, manifests and signing checked.")


if __name__ == "__main__":
    main()
