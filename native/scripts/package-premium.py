#!/usr/bin/env python3
"""Build verified local archives from the Git index and prepared release artifacts."""
import argparse
import csv
import hashlib
import html
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import struct
import subprocess
import tempfile
import wave
import zipfile

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / ".artifacts" / "premium"
VERSION = re.search(r"project\(NemesisPact VERSION ([\d.]+)", (ROOT / "native/CMakeLists.txt").read_text())[1]
PREFIX = "NEMESIS-PACT-" + VERSION
PACKAGES = ART / "Packages"
ANDROID = "NEMESIS-PACT-flat"
APK = ANDROID + ".apk"
AAB = ANDROID + "-release-unsigned.aab"
SOURCE_SCOPE = ["native", "src/score.js", "src/meshes3d.js", "src/scenery040.js",
                "THIRD_PARTY_NOTICES.md", "docs/SOURCES-AND-LICENSES.md"]
IOS_FILES = {"native/render/pact_present.h", "native/pact_vertex.h",
             "native/flat_input.h", "native/flat_viewport.h"}
# File, preview label, pixel size and expected PNG color type (None = JPEG).
ARTWORK = (
    ("steam-main.png", "Steam メイン", 1232, 706, 2),
    ("steam-header.png", "Steam ヘッダー", 920, 430, 2),
    ("steam-small.png", "Steam 小カプセル", 462, 174, 2),
    ("steam-vertical.png", "Steam 縦カプセル", 748, 896, 2),
    ("steam-library-capsule.png", "ライブラリ カプセル", 600, 900, 2),
    ("steam-library-hero.png", "ライブラリ ヒーロー", 3840, 1240, 2),
    ("steam-library-logo.png", "ライブラリ ロゴ", 1280, 640, 6),
    ("steam-app.jpg", "Steam 一覧用", 184, 184, None),
    ("steam-shortcut.png", "Steam ショートカット", 512, 512, 6),
    ("google-play-feature.png", "Google Play フィーチャー", 1024, 500, 2),
    ("google-play-icon.png", "Google Play アイコン", 512, 512, 6),
    ("apple-app-icon.png", "App Store アイコン", 1024, 1024, 2),
)
# No last sector or ending. The first four are all live combat scenes.
STORE_SHOTS = ("boss-2-warning", "first-warning", "boss-4-laser", "squadron",
               "sanctuary", "boss-3-laser", "upgrade", "boss-5")
SHOTS = ("title", "hangar", "first-choices", "first-editor", "first-battle", "first-warning",
         "first-renegotiation", "first-score", "pact", "route", "workshop", "upgrade", "squadron",
         "boss-1", "boss-2", "boss-2-laser", "boss-2-warning", "boss-3", "boss-3-laser", "boss-3-warning",
         "boss-4", "boss-4-laser", "boss-4-warning", "boss-5", "boss-5-laser", "boss-5-warning",
         "boss-6", "boss-6-laser", "boss-6-warning", "nova", "parley-ready", "perfect-parry",
         "renegotiation", "sanctuary", "score", "settings", "sound-room", "controls", "trial-pact",
         "trial-result", "trials", "trials-next")
PHONE_SHOTS = ("notary", "combat", "leviathan", "weaver", "sanctuary", "choir", "hangar", "sound")
QA_FILES = ("windows-current-20min.json", "windows-current-20min.csv", "windows-controls.json",
            "windows-1080p-20min.json", "windows-release-20min.json", "windows-140-20min.json",
            "windows-pressure-20min.json", "windows-pressure-20min.csv", "windows-software.json",
            "windows-repeat-20min.log", "windows-draw.csv", "windows-startup.json", "android-tested.json", "android-splits.json",
            "android-flow.json", "android-flight.json", "android-flight.csv", "android-audio-jdk17-0-9.log", "android-audio-jdk17-0-18.log",
            "audio-album.csv", "trials.csv", "openings.csv", "windows-draw.json", "pressure.csv",
            "amend.csv", "restore-matrix.log", "gamepad.log", "layout-final.log", "ctest.log",
            "swift-final.log", "web-tests.log")
QA_SHOTS = ("title", "hangar", "settings", "sound-room", "pact", "combat", "continue", "paused",
            "duel", "parley", "draft", "amended", "credits", "privacy", "flight-1", "flight-2")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def safe(name):
    path = PurePosixPath(name)
    require(not path.is_absolute() and path.as_posix() == name and ".." not in path.parts and
            not re.search(r'[\\:\0\r\n]', name), f"Unsafe path {name!r}")
    return name


def read(path):
    require(path.is_file() and not path.is_symlink() and path.resolve().is_relative_to(ROOT),
            f"Missing or linked input {path}")
    data = path.read_bytes()
    require(data, f"Empty input {path.name}")
    return data


def source_files():
    # Never walk a working directory. Package index blobs only, after verifying
    # that all changes to this release's source scope have been staged.
    def git(*args):
        return subprocess.check_output(["git", *args, "--", *SOURCE_SCOPE], cwd=ROOT)

    require(not git("ls-files", "--others", "--exclude-standard", "-z"),
            "Stage new native source files first")
    git("diff", "--quiet")
    files = {}
    for entry in git("ls-files", "-s", "-z").split(b"\0"):
        if not entry:
            continue
        meta, name = entry.split(b"\t", 1)
        mode, oid, stage = meta.split()
        name = safe(name.decode("utf-8"))
        if name.startswith("native/validation/"):
            continue  # historical device captures and diagnostics
        require(stage == b"0" and mode in (b"100644", b"100755"), f"Check index entry {name}")
        path = PurePosixPath(name.lower())
        require(not set(path.parts).intersection({".gradle", ".cxx", ".build", "build", "xcuserdata",
                                                 ".idea", "__pycache__", ".cache", "deriveddata"}) and
                path.name not in ("local.properties", "key.properties", "google-services.json") and
                not path.name.startswith(".env") and
                path.suffix not in (".jks", ".keystore", ".p12", ".p8", ".key", ".pem", ".mobileprovision",
                                    ".cer", ".exe", ".dll", ".so", ".apk", ".apks", ".aab", ".log", ".zip",
                                    ".ipa", ".pdb", ".obj", ".pyc", ".bak") and
                (path.suffix != ".jar" or name == "native/android/gradle/wrapper/gradle-wrapper.jar"),
                f"Unexpected archive source {name}")
        files[name] = oid
    # Batch reads avoid launching git once per file and retain binary data.
    data = subprocess.check_output(["git", "cat-file", "--batch"], cwd=ROOT,
                                   input=b"".join(oid + b"\n" for oid in files.values()))
    pos = 0
    for name, oid in files.items():
        end = data.index(b"\n", pos)
        blob, kind, size = data[pos:end].split()
        require(kind == b"blob" and blob == oid, f"Index changed for {name}")
        pos = end + 1 + int(size)
        content = data[end + 1:pos]
        require(not re.search(rb"-----BEGIN [A-Z ]*PRIVATE KEY-----", content) and
                not content.startswith(b"version https://git-lfs.github.com/"), f"Check contents of {name}")
        if name.endswith(".sh") or name.endswith("/gradlew"):
            content = content.replace(b"\r\n", b"\n")
        if name.endswith((".bat", ".cmd")):
            content = content.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        files[name] = content
        pos += 1
    require(IOS_FILES <= files.keys() and
            all(name in files for name in SOURCE_SCOPE[1:]), "Missing project inputs")
    return files


def make_zip(tag, files):
    target = PACKAGES / f"{PREFIX}-{tag}.zip"
    require(files and len({k.casefold() for k in files}) == len(files), "Empty or duplicate archive")
    with tempfile.NamedTemporaryFile(dir=PACKAGES, delete=False) as f:
        temp = Path(f.name)
    try:
        with zipfile.ZipFile(temp, "w") as bundle:
            for name, content in sorted(files.items()):
                info = zipfile.ZipInfo(safe(name))  # stable ZIP epoch
                info.create_system = 3
                executable = name.endswith((".sh", "/gradlew", ".exe"))
                info.external_attr = (0o100755 if executable else 0o100644) << 16
                compressed = name.lower().endswith((".apk", ".aab", ".jar", ".zip", ".mp4", ".png"))
                info.compress_type = zipfile.ZIP_STORED if compressed else zipfile.ZIP_DEFLATED
                bundle.writestr(info, content)
        with zipfile.ZipFile(temp) as check:
            require(set(check.namelist()) == files.keys(), f"Wrong members in {tag}")
            for name, original in files.items():
                require(check.read(name) == original, f"Failed readback {name}")
        os.replace(temp, target)
    finally:
        temp.unlink(missing_ok=True)
    print(f"{target.name}: {len(files)} files, {target.stat().st_size:,} bytes")
    return target


def steam_files():
    folder = ART / "Steam"
    manifest = read(folder / "manifest.sha256")
    files = {}
    for row in manifest.decode("utf-8-sig").splitlines():
        digest, name = row.split("  ", 1)
        safe(name)
        require(name not in files and (name.startswith("content/licenses/") or
                name in ("content/NEMESIS-PACT.exe", "content/QUICKSTART-ja.md", "content/QUICKSTART-en.md",
                         "scripts/steam-preview.vdf.in")), f"Unexpected depot member {name}")
        files[name] = read(folder / name)
        require(sha(files[name]) == digest.lower(), f"Steam manifest mismatch for {name}")
    require(len(files) == 28 and "scripts/steam-preview.vdf.in" in files,
            "Expected the local Steam template and 27 player files")
    require(files["content/NEMESIS-PACT.exe"] == read(ART / "Windows/NEMESIS-PACT.exe"), "Restage Steam")
    for lang in ("ja", "en"):
        require(files[f"content/QUICKSTART-{lang}.md"] == read(ROOT / "native/store" / lang / "QUICKSTART.md"),
                f"Restage {lang} quick start")
    files["manifest.sha256"] = manifest
    return files


def sound_room(files, source):
    """Prepare browser-playable local files without changing samples or encoding."""
    tracks = list(csv.DictReader(files["QA/audio-album.csv"].decode("utf-8-sig").splitlines()))
    require(len(tracks) == 17, "Missing verified album tracks")
    options = []
    with zipfile.ZipFile(io.BytesIO(files["Audio/NEMESIS-PACT-Soundtrack.zip"])) as album:
        for index, track in enumerate(tracks, 1):
            number = f"{index:02d}"
            name = track["File"]
            require(name.startswith(number + " - ") and name.endswith(".mp3"), f"Check track {number}")
            data = album.read(name)
            require(sha(data) == track["SHA256"].lower(), f"Retest album track {number}")
            key = f"Audio/Tracks/{number}.mp3"
            files[key] = data
            text = html.escape(number + "　" + name[5:-4])
            options.append(f'<option value="{key}">{text}</option>')

    # The game defines both the order and the action labels, so the page
    # cannot silently swap the warning / laser or normal / perfect parry.
    names = re.findall(r'\{Effect::(\w+), "([^"]+)", "([^"]+)"\}',
                       source["native/game/sound_room.inl"].decode())
    bank = source["native/tests/audio_album/render.cpp"].decode().split("constexpr Effect sounds[] = {")[1]
    require(len(names) == 17 and [v[0] for v in names] == re.findall(r"Effect::(\w+)", bank.split("};")[0]),
            "Effect order differs from the in-game sound room")
    buttons, seen = [], set()
    for index, (_, english, japanese) in enumerate(names, 1):
        key = f"Audio/Effects/SE-{index:02d}.wav"
        data = read(ART / key)
        with wave.open(io.BytesIO(data)) as sample:
            fmt = sample.getframerate(), sample.getnchannels(), sample.getsampwidth()
            frames = sample.getnframes()
            pcm = sample.readframes(frames)
            require(fmt == (48000, 2, 2) and 2400 < frames < 100800 and
                    len(pcm) == 4 * frames and any(pcm) and not any(pcm[-4096:]) and
                    sha(pcm) not in seen, f"Invalid or repeated effect {index}")
            seen.add(sha(pcm))
        files[key] = data
        buttons.append(f'<button data-sample="{key}" title="{html.escape(english)}">'
                       f'<span aria-hidden="true">{index:02d}</span>{html.escape(japanese)}</button>')
    for token, entries in (("TRACKS", options), ("EFFECTS", buttons)):
        marker = f"@@{token}@@".encode()
        require(files["index.html"].count(marker) == 1, "Missing player template field " + token)
        files["index.html"] = files["index.html"].replace(marker, "\n".join(entries).encode())


def storefront(files, source):
    """Render the review index and collect a separate images-only archive."""
    cards, selected = [], {}
    for name, label, w, h, color_type in ARTWORK:
        key = "StoreArt/" + name
        if name == "apple-app-icon.png":
            data = source["native/ios/NemesisPact/Assets.xcassets/AppIcon.appiconset/AppIcon.png"]
        else:
            data = read(ART / key)
        if color_type is None:
            # Baseline or progressive 8-bit JPEG, three channels.
            frame = re.search(rb"\xff[\xc0\xc2]\x00\x11\x08(.{4})\x03", data, re.S)
            require(data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9") and frame and
                    struct.unpack(">HH", frame[1]) == (h, w), f"Check JPEG for {key}")
        else:
            require(data.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR") and
                    data[16:26] == struct.pack(">IIBB", w, h, 8, color_type) and
                    data.endswith(b"IEND\xaeB\x60\x82"), f"Check PNG for {key}")
        if name == "google-play-icon.png":
            require(len(data) <= 1024 * 1024 and b"sRGB" in data[:data.index(b"IDAT")],
                    "Check the Google Play icon size and color space")
        files[key] = selected[key] = data
        cards.append(f'<a href="{key}" target="_blank" rel="noopener">'
                     f'<img src="{key}" alt="" width="{w}" height="{h}" loading="lazy">'
                     f'{html.escape(label)}<small>{w} × {h}　{name.split(".")[-1].upper()}</small></a>')
    for lang in ("ja", "en"):
        for platform, folder, scenes in (("Windows", "Gallery", STORE_SHOTS),
                                         ("Android", "GooglePlay", PHONE_SHOTS)):
            for i, scene in enumerate(scenes, 1):
                key = f"Screenshots/{platform}/{lang}/{i:02d}-{scene}.png"
                selected[key] = files[f"{folder}/{lang}/{scene}.png"]
    require(len(selected) == 44 and all(name.endswith((".png", ".jpg")) for name in selected),
            "Check the artwork-only archive")
    marker = b"@@STORE_ART@@"
    require(files["index.html"].count(marker) == 1, "Missing artwork placeholder")
    files["index.html"] = files["index.html"].replace(marker, "\n".join(cards).encode())
    return selected


def preview_assets(paths, steam, source):
    """Only add the named QA exports. Keep the private development logs out."""
    files = {"Packages/" + p.name: read(p) for p in paths}
    files.update({"Steam/" + name: data for name, data in steam.items()})
    files["index.html"] = source["native/scripts/release-preview.html"].replace(
        b"@@VERSION@@", VERSION.encode())
    # Bundle the submission notes with the private review kit only.
    for name, content in source.items():
        if name.startswith("native/") and name.endswith(".md"):
            files["Guide/" + name[7:]] = content
    files["Guide/START-HERE.txt"] = (
        "NEMESIS PACT " + VERSION + "\n\n"
        "ローカル確認用の資料一式です。ZIPを展開し、index.html を開いてください。\n"
        "プレイヤー向けの Windows ZIP は Packages にあります。\n"
        "Android の APK は検証署名、配布用 AAB は未署名です。iOS は Xcode 用ソースです。\n"
        "Steam の VDF はプレビュー用テンプレートです。価格と公開設定は変更していません。\n"
        "掲載原稿の空欄、権利、署名、実機動作、ストアでの購入金額を公開前に確認してください。\n"
        "ソースと検証資料を含むため、この一式をそのまま一般配布しないでください。\n"
        "手順中のソースコードへの相対リンクは native-source.zip の展開先で利用できます。\n"
    ).encode("utf-8")
    verification = read(ART / "Android/android-unsigned-verification.json")
    files["Android/android-unsigned-verification.json"] = verification
    packages = json.loads(verification)["packages"]
    for name in (APK, AAB):
        content = read(ART / "Android" / name)
        require(packages[name]["sha256"].lower() == sha(content), f"Unverified Android output {name}")
        files["Android/" + name] = content
    require(not packages[AAB]["signed"] and packages[APK]["signing"] == "test", "Unexpected signing state")
    # Compare the notices against the actual source bundled for iOS, too.
    for font in ("Barlow", "BIZUDPGothic", "InstrumentSerif"):
        file = font + "-OFL.txt"
        original = source["native/game/fonts/" + file].replace(b"\r\n", b"\n")
        require(steam["content/licenses/" + file].replace(b"\r\n", b"\n") == original,
                f"Restage the Windows notice for {font}")
        for name, prefix in ((APK, ""), (AAB, "base/")):
            with zipfile.ZipFile(ART / "Android" / name) as android:
                packaged = android.read(prefix + "assets/licenses/" + file)
                require(packaged.replace(b"\r\n", b"\n") == original, f"Rebuild {name} with {file}")
    for lang in ("ja", "en"):
        key = f"Manual/NEMESIS-PACT-Manual-{lang}.pdf"
        data = read(ART / key)
        require(data.startswith(b"%PDF-") and b"%%EOF" in data[-256:] and
                len(re.findall(rb"/Type\s*/Page\b", data)) == 6 and
                not re.search(rb"(?i)file://|/JavaScript\b|/Launch\b|/EmbeddedFile\b", data),
                f"Check the six-page {lang} player guide")
        files[key] = data
        for edit in ("Preview", "Gameplay"):
            key = f"Media/NEMESIS-PACT-{edit}-{lang}.mp4"
            files[key] = read(ART / key)
        for folder, scenes in (("Gallery", SHOTS), ("GooglePlay", PHONE_SHOTS)):
            for scene in scenes:
                key = f"{folder}/{lang}/{scene}.png"
                data = read(ART / key)
                require(data.startswith(b"\x89PNG\r\n\x1a\n") and
                        data[16:24] == b"\x00\x00\x07\x80\x00\x00\x04\x38", f"Check dimensions for {key}")
                files[key] = data
    key = "Audio/NEMESIS-PACT-Overture.wav"
    files[key] = read(ART / key)
    key = "Audio/NEMESIS-PACT-Soundtrack.zip"
    with zipfile.ZipFile(ART / key) as album:
        tracks = [s for s in album.namelist() if s.lower().endswith((".mp3", ".m4a", ".flac"))]
        require(len(tracks) == 17 and album.testzip() is None, "Incomplete soundtrack")
    files[key] = read(ART / key)
    for name in QA_FILES:
        key = "QA/" + name
        content = read(ART / key)
        require(not re.search(rb"(?i)[a-z]:[/\\]|/users/|/home/|private key|access_token", content),
                f"Remove local information from {key}")
        files[key] = content
    sound_room(files, source)
    windows = json.loads(files["QA/windows-startup.json"])
    software = json.loads(files["QA/windows-software.json"])
    device = json.loads(files["QA/android-tested.json"])
    require(windows["vulkan_driver_selection"] == "system" and
            software["vulkan_driver_selection"] == "explicit" and
            software["sha256"] == windows["sha256"] and software["version"] == VERSION and
            software["frames"] == windows["frames"] == 600 and
            software["primary_exit"] == software["independent_exit"] == software["reopen_exit"] == 0 and
            software["conflict_exit"] == 2 and software["timeouts_500ms"] == 0,
            "Retest the Windows player with the system and test Vulkan drivers")
    require(windows["sha256"].lower() == sha(steam["content/NEMESIS-PACT.exe"]) and
            windows["version"] == VERSION and windows["primary_exit"] == windows["independent_exit"] ==
            windows["reopen_exit"] == 0 and windows["conflict_exit"] == 2 and
            windows["confirmed_resizes"] == 3 and windows["responses"] >= 20 and
            windows["timeouts_500ms"] == 0, "Retest Windows launch")
    journey = json.loads(files["QA/windows-controls.json"])
    require(journey["sha256"] == windows["sha256"] and journey["version"] == VERSION and
            journey["languages"] == ["ja", "en"] and journey["route_pact_combat"] and
            journey["save_reopen_confirm_end"], "Retest keyboard and saves")
    performance = json.loads(files["QA/windows-current-20min.json"])
    require(performance["seconds"] >= 1200 and performance["frames"] > 0 and
            not performance["smoke"], "Missing complete real-time Vulkan run")
    flow = json.loads(files["QA/android-flow.json"])
    require(flow["settings_checks"] == 20 and flow["package_sha256"].lower() ==
            device["device_sha256"].lower() == device["apk_sha256"].lower() ==
            packages[APK]["sha256"].lower(), "Retest installed Android binary")
    splits = json.loads(files["QA/android-splits.json"])
    require(splits["aab_sha256"].lower() == sha(files["Android/" + AAB]) and
            len(splits["local_split_sha256"]) >= 2 and
            sorted(splits["local_split_sha256"]) == sorted(splits["installed_split_sha256"]) and
            splits["variant"] == "flatRelease" and splits["signing"] == "test" and
            splits["resume"] and splits["on_home"] == "paused", "Retest Android split installation")
    mobile = json.loads(files["QA/android-flight.json"])
    polls = list(csv.DictReader(files["QA/android-flight.csv"].decode("utf-8-sig").splitlines()))
    require(mobile["aab_sha256"] == splits["aab_sha256"] and
            sorted(mobile["installed_split_sha256"]) == sorted(splits["installed_split_sha256"]) and
            mobile["package"] == splits["app"] and mobile["emulator"] and
            mobile["wall_seconds"] >= mobile["requested_seconds"] >= 1200 and
            mobile["missing_overlaps"] == 0 and len(polls) == mobile["polls"] and
            sum(int(row["intervals"]) for row in polls) == mobile["valid_intervals"] and
            int(polls[-1]["missing_overlaps"]) == 0 and len(mobile["completed_demo_scores"]) == 2,
            "Check Android presentation interval coverage and package identities")
    for shot in QA_SHOTS:
        key = "QA/Android/" + shot + ".png"
        files[key] = read(ART / key)
    store_art = make_zip("StoreArt", storefront(files, source))
    files["Packages/" + store_art.name] = read(store_art)
    for name, data in files.items():
        if name in ("index.html", "StoreArt/apple-app-icon.png") or name.startswith(("Guide/", "Audio/Tracks/")):
            output = ART / name
            output.parent.mkdir(exist_ok=True, parents=True)
            output.write_bytes(data)
    files["manifest.sha256"] = checksums(files)
    (ART / "manifest.sha256").write_bytes(files["manifest.sha256"])
    return files, store_art


def checksums(files):
    return "".join(f"{sha(data)}  {name}\n" for name, data in sorted(files.items())).encode("utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--complete", action="store_true",
                        help="Include prepared QA results, media and original store materials in a private kit")
    args = parser.parse_args()
    PACKAGES.mkdir(parents=True, exist_ok=True)
    source = source_files()
    steam = steam_files()
    player = {key[8:]: data for key, data in steam.items() if key.startswith("content/")}
    ios = {key: value for key, value in source.items()
           if key.startswith(("native/ios/", "native/game/", "native/audio/")) or
           key in IOS_FILES or key in SOURCE_SCOPE[1:]}
    paths = [make_zip("Windows", player), make_zip("iOS-source", ios), make_zip("native-source", source)]
    if args.complete:
        review, store_art = preview_assets(paths, steam, source)
        paths.extend([store_art, make_zip("ReleaseKit", review)])
    (PACKAGES / "SHA256SUMS.txt").write_bytes(checksums({p.name: read(p) for p in paths}))


if __name__ == "__main__":
    main()
