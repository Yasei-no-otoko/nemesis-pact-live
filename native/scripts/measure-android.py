#!/usr/bin/env python3
"""Read SurfaceFlinger presentation times for one running, foreground Android player.

No installation, inputs, settings changes, log clearing or system-wide tracing.
Run this on a connected device with USB debugging already authorized. Supply its
adb serial explicitly. With the game open in landscape, begin a flight and keep
it on screen until the command finishes. Use the demo for repeatable comparisons.
"""
import argparse
import csv
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import time

PACKAGE = "net.nemesispact.nativegame"
ACTIVITY = PACKAGE + "/" + PACKAGE + ".PactActivity"
LAYER = re.compile(r"(?:^|^RequestedLayerState\{)(" + re.escape(ACTIVITY) + r"(?:#\d+)?)(?=$|[ }])")
PENDING = 2 ** 63 - 1


def parse_times(dump):
    # AOSP FrameTracker::dumpStats emits desired, actual and ready timestamps
    # in ns. Read actualPresentTime only. Zero and INT64_MAX are invalid.
    # https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/services/surfaceflinger/FrameTracker.cpp
    values = []
    for row in dump.splitlines():
        cols = row.split()
        if len(cols) == 3 and all(n.lstrip("-").isdigit() for n in cols):
            ns = int(cols[1])
            if 0 < ns < PENDING:
                values.append(ns)
    return sorted(set(values))


class History:
    """Drop overlapping ring entries and never join intervals across lost samples."""

    def __init__(self, first):
        if not first:
            raise RuntimeError("No valid presentation times. Check the foreground activity and driver.")
        self.last = first[-1]
        self.gaps = 0
        self.deltas = []

    def update(self, values):
        if not values:
            raise RuntimeError("Presentation history became unavailable")
        if self.last > values[-1]:
            raise RuntimeError("Surface history moved backwards")
        if self.last not in values:
            self.gaps += 1
            self.last = values[0]
        before = len(self.deltas)
        for current in values:
            if current > self.last:
                self.deltas.append(current - self.last)
                self.last = current
        return len(self.deltas) - before

    def summary(self):
        data = sorted(self.deltas)
        if not data:
            raise RuntimeError("No newly presented frames")
        def percentile(q):
            return round(data[math.ceil(len(data) * q) - 1] / 1e6, 3)
        return dict(valid_intervals=len(data), missing_overlaps=self.gaps,
                    sampled_seconds=round(sum(data) / 1e9, 4),
                    sampled_fps=round(len(data) * 1e9 / sum(data), 4),
                    interval_ms=dict(p50=percentile(.50), p95=percentile(.95),
                                     p99=percentile(.99), maximum=percentile(1)),
                    over_50_ms=sum(d > 50_000_000 for d in data),
                    over_250_ms=sum(d > 250_000_000 for d in data))


def run(args):
    def shell(*cmd):
        proc = subprocess.run([args.adb, "-s", args.serial, "shell", *cmd],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              encoding="utf-8", errors="replace", timeout=12)
        if proc.returncode:
            raise RuntimeError("Android command failed. Check the running game and device connection.")
        return proc.stdout.strip()

    def layer():
        names = [match[1] for row in shell("dumpsys", "SurfaceFlinger", "--list").splitlines()
                 if (match := LAYER.match(row.strip()))]
        if len(names) != 1:
            raise RuntimeError("Expected one regular NEMESIS PACT activity surface")
        return names[0]

    def verify_foreground():
        if shell("pidof", PACKAGE) != pid or layer() != surface:
            raise RuntimeError("The active process or game surface changed")
        windows = shell("dumpsys", "window", "displays")
        if not any(PACKAGE in line and "mCurrentFocus=" in line for line in windows.splitlines()):
            raise RuntimeError("Keep NEMESIS PACT in the foreground")

    def observe():
        return parse_times(shell("dumpsys", "SurfaceFlinger", "--latency", surface))

    pid = shell("pidof", PACKAGE)
    if not pid.isdigit():
        raise RuntimeError("Expected one running player")
    surface = layer()
    verify_foreground()
    device = dict(api=shell("getprop", "ro.build.version.sdk"), abi=shell("getprop", "ro.product.cpu.abi"),
                  page_bytes=int(shell("getconf", "PAGE_SIZE")),
                  emulator=shell("getprop", "ro.kernel.qemu") == "1")
    args.out.mkdir(parents=True, exist_ok=False)
    h = History(observe())
    start = last_check = last_frame = time.monotonic()
    polls = 0
    with (args.out / "polls.csv").open("x", newline="", encoding="utf-8") as stream:
        rows = csv.writer(stream)
        rows.writerow(("elapsed_seconds", "intervals", "missing_overlaps", "max_interval_ms"))
        while True:
            due = min(start + args.seconds, start + (polls + 1) * args.poll)
            time.sleep(max(0, due - time.monotonic()))
            count = h.update(observe())
            now = time.monotonic()
            polls += 1
            if count:
                last_frame = now
            if now - last_frame > 10:
                raise RuntimeError("No newly presented frame for 10 seconds")
            longest = round(max(h.deltas[-count:]) / 1e6, 3) if count else ""
            rows.writerow((round(now - start, 4), count, h.gaps, longest))
            if now - last_check >= 30 or now - start >= args.seconds:
                stream.flush()
                verify_foreground()
                print(f"{now - start:.1f} s   {len(h.deltas)} intervals   {h.gaps} lost overlaps", flush=True)
                last_check = now
            if now - start >= args.seconds:
                break
    result = dict(package=PACKAGE, **device, requested_seconds=args.seconds,
                  wall_seconds=round(now - start, 4), polls=polls, **h.summary())
    (args.out / "summary.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))
    if h.gaps:
        raise SystemExit("Incomplete coverage. Reduce --poll and repeat.")


if __name__ == "__main__":
    sdk = os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME")
    default = shutil.which("adb")
    if not default and sdk:
        default = str(Path(sdk) / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb"))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", default=default, required=not default)
    parser.add_argument("--serial", required=True)
    parser.add_argument("--seconds", type=int, default=1200)
    parser.add_argument("--poll", type=float, default=.75, help="Host seconds between samples")
    parser.add_argument("--out", type=Path, required=True, help="New folder for the summary and sample counts")
    options = parser.parse_args()
    if options.seconds < 2 or not .25 <= options.poll <= 3:
        parser.error("Use at least 2 seconds and a polling interval between 0.25 and 3 seconds")
    run(options)
