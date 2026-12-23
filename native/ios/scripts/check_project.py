"""Validate the actual Xcode target graph, app metadata and build inputs without a simulator."""
import json
import plistlib
import re
import struct
import subprocess
import zlib
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "NemesisPact"
PROJECT = ROOT / "NemesisPact.xcodeproj"


def require(condition, message):
    if not condition:
        raise SystemExit(f"FAIL - {message}")


def plist(path):
    with path.open("rb") as stream:
        return plistlib.load(stream)


def validate_cpp_inputs(sources):
    """Check the transitive local includes in a checkout or an extracted iOS source kit."""
    native = ROOT.parent
    paths = [path.resolve() for path in sources if path.suffix == ".cpp"]
    paths.append(APP / "PactBridge.h")
    seen = set()
    include = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)
    while paths:
        source = paths.pop()
        if source in seen:
            continue
        require(source.is_file(), f"missing native source {source.name}")
        seen.add(source)
        for name in include.findall(source.read_text(encoding="utf-8")):
            lookup = (source.parent, native / "game", native / "audio", native)
            path = next(((folder / name).resolve() for folder in lookup if (folder / name).is_file()), None)
            require(path and native in path.parents, f"{source.name} cannot include {name} from the package")
            paths.append(path)
    print(f"PASS - {len(seen)} C++ inputs including generated fonts, models, audio and viewport headers")


def validate_target():
    project = json.loads(subprocess.check_output([
        "plutil", "-convert", "json", "-o", "-", str(PROJECT / "project.pbxproj")
    ]))
    objects = project["objects"]
    root = objects[project["rootObject"]]
    targets = {objects[key]["name"]: key for key in root["targets"]}
    app = objects[targets["NemesisPact"]]
    tests = objects[targets["NemesisPactUITests"]]
    require(app["productType"] == "com.apple.product-type.application", "missing iOS app target")
    require(tests["productType"] == "com.apple.product-type.bundle.ui-testing", "missing UI tests")
    require(any(objects[k]["target"] == targets["NemesisPact"] for k in tests["dependencies"]),
            "UI tests must build their host")

    scheme = ElementTree.parse(PROJECT / "xcshareddata/xcschemes/NemesisPact.xcscheme")
    for ref in scheme.iter("BuildableReference"):
        require(targets.get(ref.get("BlueprintName")) == ref.get("BlueprintIdentifier"),
                "scheme references the wrong buildable")
    archive = scheme.findall(".//BuildActionEntry[@buildForArchiving='YES']/BuildableReference")
    require([ref.get("BlueprintName") for ref in archive] == ["NemesisPact"], "archive target")
    require(scheme.find("ArchiveAction").get("buildConfiguration") == "Release", "archive configuration")
    require(scheme.find(".//TestableReference[@skipped='NO']/BuildableReference").get(
        "BlueprintName") == "NemesisPactUITests", "test action")

    for obj in objects.values():
        if obj["isa"] == "PBXFileReference" and obj["sourceTree"] == "SOURCE_ROOT":
            require((ROOT / obj["path"]).exists(), f"missing {obj['path']}")

    def phase(target, kind):
        found = []
        for key in target["buildPhases"]:
            step = objects[key]
            if step["isa"] == f"PBX{kind}BuildPhase":
                for build in step["files"]:
                    found.append(objects[objects[build]["fileRef"]]["path"])
        require(len(found) == len(set(found)), f"duplicate {kind}")
        return {ROOT / name for name in found}

    sources = phase(app, "Sources")
    expected = {p for p in APP.glob("*") if p.suffix in {".swift", ".cpp", ".metal"}}
    for folder in ("game", "audio"):
        expected.update((ROOT / ".." / folder).glob("*.cpp"))
    require(expected == sources, f"unexpected or missing source files {expected ^ sources}")
    validate_cpp_inputs(sources)
    require(phase(tests, "Sources") == {ROOT / "Tests/NemesisPactUITests.swift"}, "UI test membership")
    resources = {APP / "Assets.xcassets", APP / "PrivacyInfo.xcprivacy"}
    resources.update((ROOT / "../game/fonts").glob("*-OFL.txt"))
    require(len(resources) >= 5 and phase(app, "Resources") == resources, "resources and font licenses")
    required = {"AVFoundation", "AudioToolbox", "Foundation", "GameController", "Metal", "MetalKit",
                "QuartzCore", "UIKit"}
    require({p.stem for p in phase(app, "Frameworks")} == required, "framework membership")
    require(not any(x["isa"] in {"PBXShellScriptBuildPhase", "XCRemoteSwiftPackageReference"}
                    for x in objects.values()), "unexpected script or remote package in build graph")

    def configs(target):
        ids = objects[target["buildConfigurationList"]]["buildConfigurations"]
        return {objects[i]["name"]: objects[i]["buildSettings"] for i in ids}

    require(set(configs(app)) == {"Debug", "Release"}, "debug and release configurations")
    for name, cfg in configs(app).items():
        config = {**configs(root)[name], **cfg}
        for key, value in {
            "MARKETING_VERSION": "1.4.0", "CURRENT_PROJECT_VERSION": "1",
            "INFOPLIST_FILE": "NemesisPact/Info.plist",
            "SWIFT_OBJC_BRIDGING_HEADER": "NemesisPact/PactBridge.h",
            "CLANG_CXX_LANGUAGE_STANDARD": "c++17", "IPHONEOS_DEPLOYMENT_TARGET": "16.0",
            "TARGETED_DEVICE_FAMILY": "1,2", "ASSETCATALOG_COMPILER_APPICON_NAME": "AppIcon",
        }.items():
            require(str(config.get(key)) == value, f"{name} {key}")
        require(config["PRODUCT_BUNDLE_IDENTIFIER"] and "PACT_PRIVACY_POLICY_URL" in config,
                "missing signing ID or privacy setting")
        paths = set(config["HEADER_SEARCH_PATHS"])
        require({"$(SRCROOT)/../game", "$(SRCROOT)/../audio", "$(SRCROOT)/.."} <= paths,
                "missing native header search path")
    export = plist(ROOT / "scripts/ExportOptions.plist")
    require(export["method"] == "app-store-connect" and export["destination"] == "export"
            and export["manageAppVersionAndBuildNumber"] is False
            and export["uploadSymbols"] is False, "local IPA export settings")
    print(f"PASS - Xcode scheme, test dependency, {len(sources)} sources, "
          f"{len(resources)} resources, {len(required)} frameworks")


def validate_metadata():
    info = plist(APP / "Info.plist")
    require(info["CFBundleIdentifier"] == "$(PRODUCT_BUNDLE_IDENTIFIER)", "signing ID substitution")
    require(info["CFBundleVersion"] == "$(CURRENT_PROJECT_VERSION)" and
            info["CFBundleShortVersionString"] == "$(MARKETING_VERSION)", "marketing and build version")
    require(info["PACTPrivacyPolicyURL"] == "$(PACT_PRIVACY_POLICY_URL)", "optional policy URL")
    require(set(info["CFBundleLocalizations"]) == {"en", "ja"}, "Japanese and English localizations")
    scene = info["UIApplicationSceneManifest"]["UISceneConfigurations"]["UIWindowSceneSessionRoleApplication"]
    require(scene[0]["UISceneDelegateClassName"] == "$(PRODUCT_MODULE_NAME).SceneDelegate", "scene delegate")
    landscape = {"UIInterfaceOrientationLandscapeLeft", "UIInterfaceOrientationLandscapeRight"}
    portrait = {"UIInterfaceOrientationPortrait", "UIInterfaceOrientationPortraitUpsideDown"}
    require(set(info["UISupportedInterfaceOrientations"]) == landscape, "iPhone rotation")
    require(set(info["UISupportedInterfaceOrientations~ipad"]) == landscape | portrait, "iPad rotation")
    require(not any(k.endswith("UsageDescription") or k in ("UIBackgroundModes", "NSAppTransportSecurity")
                    for k in info), "unexpected permissions or network override")
    privacy = plist(APP / "PrivacyInfo.xcprivacy")
    require(privacy["NSPrivacyTracking"] is False and not privacy["NSPrivacyTrackingDomains"] and
            not privacy["NSPrivacyCollectedDataTypes"], "tracking or collection declaration")
    reasons = {item["NSPrivacyAccessedAPIType"]: item["NSPrivacyAccessedAPITypeReasons"]
               for item in privacy["NSPrivacyAccessedAPITypes"]}
    require(reasons == {"NSPrivacyAccessedAPICategoryFileTimestamp": ["C617.1"],
                        "NSPrivacyAccessedAPICategorySystemBootTime": ["35F9.1"]}, "privacy reasons")
    print("PASS - app metadata, orientations, localization and privacy manifest")


def validate_icon():
    catalog = APP / "Assets.xcassets"
    for entry in catalog.glob("**/Contents.json"):
        json.loads(entry.read_text(encoding="utf-8"))
    require((catalog / "LaunchInk.colorset/Contents.json").is_file(), "launch color")
    icon = catalog / "AppIcon.appiconset"
    image, = json.loads((icon / "Contents.json").read_text(encoding="utf-8"))["images"]
    require(image["size"] == "1024x1024" and image["idiom"] == "universal" and
            image["platform"] == "ios", "app icon metadata")
    raw = (icon / image["filename"]).read_bytes()
    require(raw.startswith(b"\x89PNG\r\n\x1a\n"), "PNG header")
    offset, compressed, ended = 8, bytearray(), False
    while offset < len(raw):
        size, kind = struct.unpack_from(">I4s", raw, offset)
        value = raw[offset + 8:offset + 8 + size]
        crc, = struct.unpack_from(">I", raw, offset + 8 + size)
        require(zlib.crc32(kind + value) == crc and kind != b"tRNS", "icon integrity or transparency")
        if kind == b"IHDR":
            require(struct.unpack(">IIBBBBB", value) == (1024, 1024, 8, 2, 0, 0, 0), "RGB PNG dimensions")
        if kind == b"IDAT":
            compressed += value
        if kind == b"IEND":
            ended = True
        offset += 12 + size
    require(ended and len(zlib.decompress(compressed)) == 1024 * (1024 * 3 + 1), "PNG pixels")
    for layer in ("NotaryBackground", "NotaryForeground"):
        svg = ElementTree.parse(ROOT / f"Artwork/{layer}.svg")
        require(svg.getroot().get("viewBox") == "0 0 1024 1024", f"{layer} artboard")
    print("PASS - original vector layers, 1024 x 1024 opaque RGB app icon")


def validate_shader():
    shader = (APP / "Pact.metal").read_text(encoding="utf-8")
    renderer = (APP / "MetalRenderer.swift").read_text(encoding="utf-8")
    for stage in ("pactVertex", "pactFragment"):
        require(stage in shader and f'makeFunction(name: "{stage}")' in renderer, f"Metal function {stage}")
    require("packed_float3 position" in shader and "uchar4 rgba" in shader, "16-byte vertex packing")
    require("0.08f * p.z" in shader and "0.65f - 0.002f * p.z" in shader and
            "p.z < -4000.0f" in shader and "0.001f" in shader, "world and UI projection")
    require("bgra8Unorm_srgb" in renderer and "lessEqual" in renderer and
            "depth32Float" in renderer, "color or depth target")
    print("PASS - shader names and vertex, projection, color and depth conventions (source checks)")


if __name__ == "__main__":
    validate_target()
    validate_metadata()
    validate_icon()
    validate_shader()
