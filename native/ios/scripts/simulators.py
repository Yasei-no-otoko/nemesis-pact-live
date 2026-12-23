"""Pick one available iPhone and one iPad for separate XCTest runs."""
import json
import re
import sys


def select(devices):
    selected = {}
    for runtime, entries in devices.items():
        match = re.search(r"\.iOS-(\d+)-(\d+)", runtime)
        if not match:
            continue
        version = tuple(map(int, match.groups()))
        if version < (16, 0):
            continue
        for device in entries:
            kind = device.get("deviceTypeIdentifier", "").split(".")[-1].split("-")[0]
            if kind not in ("iPhone", "iPad") or not device.get("isAvailable", True):
                continue
            score = (device.get("state") == "Booted", version, device["udid"])
            if kind not in selected or score > selected[kind]:
                selected[kind] = score
    return [selected[key][-1] for key in sorted(selected)]


if __name__ == "__main__":
    ids = select(json.load(sys.stdin)["devices"])
    if not ids:
        raise SystemExit("No available iOS 16+ simulators. Install a runtime or specify SIMULATOR_UDID.")
    print("\n".join(ids))
