"""Regenerate the checked-in SPIR-V with the Vulkan SDK / Android NDK glslc."""
import pathlib
import struct
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
    for stage in ("vert", "frag"):
        spv = pathlib.Path(tmp) / "shader.spv"
        subprocess.run([sys.argv[1], "--target-env=vulkan1.0", "-O", str(root / f"game.{stage}"), "-o", str(spv)], check=True)
        words = [f"0x{w:08x}" for (w,) in struct.iter_unpack("<I", spv.read_bytes())]
        (root / f"{stage}.inc").write_text("\n".join(", ".join(words[n:n+8]) + "," for n in range(0,len(words),8))+"\n")
