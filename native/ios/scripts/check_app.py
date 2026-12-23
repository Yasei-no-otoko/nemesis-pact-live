"""Inspect a built device app, signed Xcode archive or local App Store export on macOS."""
import argparse
import datetime
import os
import plistlib
import subprocess
import tempfile
from pathlib import Path
from urllib.parse import urlsplit

from check_project import APP, ROOT, plist, require


def require_valid_policy(address, required=False):
    if not address:
        require(not required, "set PACT_PRIVACY_POLICY_URL and rebuild before App Review")
        return
    try:
        url = urlsplit(address)
        host = url.hostname
        port = url.port
    except ValueError:
        raise SystemExit("FAIL - malformed privacy policy URL") from None
    require(url.scheme == "https" and host and url.username is None and url.password is None
            and port != 0 and not any(c.isspace() or ord(c) < 32 for c in address),
            "invalid privacy policy URL")
    if required:
        reserved = ("localhost", "invalid", "example", "test", "example.com", "example.net", "example.org")
        host = host.rstrip(".").lower()
        require(not any(host == item or host.endswith("." + item) for item in reserved),
                "replace the example policy URL with the published URL")
        print("PASS - in-app policy URL configured. Check the public page and App Store Connect separately.")


def inspect_bundle(app, bundle, build, version, require_policy):
    require(app.is_dir() and app.suffix == ".app", "device app bundle")
    info = plist(app / "Info.plist")
    require(info["CFBundleIdentifier"] == bundle, "unexpected bundle ID")
    require(info["CFBundleVersion"] == build and info["CFBundleShortVersionString"] == version,
            "unexpected build or version")
    require(info.get("DTPlatformName") == "iphoneos" and info.get("DTSDKName", "").startswith("iphoneos"),
            "archive must be a device build")
    require(set(info["UIDeviceFamily"]) == {1, 2}, "iPhone and iPad support")
    require(info.get("CFBundleIcons", {}).get("CFBundlePrimaryIcon"), "app icon")
    policy = info.get("PACTPrivacyPolicyURL", "")
    require_valid_policy(policy, require_policy)
    if "PACT_PRIVACY_POLICY_URL" in os.environ:
        require(policy == os.environ["PACT_PRIVACY_POLICY_URL"], "unexpected built policy URL")
    if not policy:
        print("NOTE - privacy and credits are offline only. No optional browser link configured.")
    require(plist(app / "PrivacyInfo.xcprivacy") == plist(APP / "PrivacyInfo.xcprivacy"),
            "privacy manifest differs from reviewed source")
    for asset in ["Assets.car", "default.metallib", info["CFBundleExecutable"]]:
        path = app / asset
        require(path.is_file() and path.stat().st_size, f"missing bundle asset {asset}")
    for source in (ROOT / "../game/fonts").glob("*-OFL.txt"):
        require((app / source.name).read_bytes() == source.read_bytes(), f"license {source.name}")
    require(not list(app.rglob("*.xctest")), "test payload in app")
    binary = app / info["CFBundleExecutable"]
    archs = subprocess.check_output(["xcrun", "lipo", "-archs", str(binary)], text=True).split()
    require("arm64" in archs and "x86_64" not in archs, "device architecture")
    print(f"PASS - {bundle} {version} ({build}), {info['DTSDKName']}, Metal, assets and licenses")


def inspect_signature(app, bundle, team, store):
    subprocess.run(["codesign", "--verify", "--deep", "--strict", "--verbose=2", str(app)], check=True)
    entitlements = plistlib.loads(subprocess.check_output([
        "codesign", "-d", "--entitlements", "-", str(app)
    ]))
    identifier = entitlements.get("application-identifier", "")
    # A different app may end in the same bundle suffix. The component before
    # the first dot is the App ID prefix, which can differ from the team ID.
    prefix, separator, signed_bundle = identifier.partition(".")
    require(prefix and separator and signed_bundle == bundle, "signature bundle identifier")
    require(entitlements.get("com.apple.developer.team-identifier") == team, "signature team identifier")
    profile_file = app / "embedded.mobileprovision"
    if profile_file.is_file():
        profile = plistlib.loads(subprocess.check_output(["security", "cms", "-D", "-i", str(profile_file)]))
        require(team in profile["TeamIdentifier"], "profile team identifier")
        require(prefix in profile["ApplicationIdentifierPrefix"], "App ID prefix")
        require(profile["ExpirationDate"] > datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None),
                "expired provisioning profile")
        if store:
            require(not profile.get("ProvisionedDevices") and not profile.get("ProvisionsAllDevices"),
                    "non-store provisioning profile")
    if store:
        require(not entitlements.get("get-task-allow"), "debug entitlement in distribution export")
        details = subprocess.run(["codesign", "-dv", "--verbose=4", str(app)], check=True,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout
        require("Authority=Apple Distribution:" in details or "Authority=iPhone Distribution:" in details,
                "not signed with an Apple distribution identity")
    print("PASS - local signature and identifiers" + (" (store export)" if store else " (archive)"))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("kind", choices=["device", "archive", "ipa", "settings"])
    parser.add_argument("path", type=Path, nargs="?")
    parser.add_argument("--team", default=os.environ.get("DEVELOPMENT_TEAM"))
    parser.add_argument("--bundle", default=os.environ.get("PRODUCT_BUNDLE_IDENTIFIER"))
    parser.add_argument("--build", default=os.environ.get("CURRENT_PROJECT_VERSION", "1"))
    parser.add_argument("--version", default="1.4.0")
    parser.add_argument("--require-policy", action="store_true",
                        help="check the configured link before App Review without opening it")
    args = parser.parse_args()
    require_valid_policy(os.environ.get("PACT_PRIVACY_POLICY_URL", ""), args.require_policy and args.kind == "settings")
    if args.kind == "settings":
        return
    require(args.bundle and args.path and args.path.exists(), "bundle identifier and build path required")
    if args.kind != "device":
        require(args.team, "signing team required")
    if args.kind == "ipa":
        with tempfile.TemporaryDirectory(prefix="pact-export-") as temporary:
            subprocess.run(["ditto", "-x", "-k", str(args.path), temporary], check=True)
            app, = (Path(temporary) / "Payload").glob("*.app")
            inspect_bundle(app, args.bundle, args.build, args.version, args.require_policy)
            inspect_signature(app, args.bundle, args.team, True)
    elif args.kind == "archive":
        app, = (args.path / "Products/Applications").glob("*.app")
        require((args.path / "dSYMs" / (app.name + ".dSYM")).is_dir(), "archive debugging symbols")
        inspect_bundle(app, args.bundle, args.build, args.version, args.require_policy)
        inspect_signature(app, args.bundle, args.team, False)
    else:
        inspect_bundle(args.path, args.bundle, args.build, args.version, args.require_policy)


if __name__ == "__main__":
    main()
