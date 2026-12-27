"""Verify the merged ESP32-S3 image and optional preload, without a board."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("build", type=Path)
parser.add_argument("--jar", type=Path)
args = parser.parse_args()
root = args.build
image = (root / "AvatarS3-N16R8-0x0.bin").read_bytes()
app = (root / "AvatarS3.bin").read_bytes()
table = (root / "partition_table/partition-table.bin").read_bytes()
assert image[0] == app[0] == 0xE9 and image[12:14] == app[12:14] == b"\x09\x00"
assert image[0x8000:0x8000+len(table)] == table
assert image[0x10000:] == app
assert sha256(app[:-32]).digest() == app[-32:]
parts = {}
for off in range(0, len(table), 32):
    magic, typ, sub, addr, length, name, flags = struct.unpack_from("<HBBII16sI", table, off)
    if magic != 0x50AA:
        break
    parts[name.rstrip(b"\0").decode()] = (addr, length)
assert parts["factory"] == (0x10000, 0x500000)
assert parts["games"] == (0x510000, 0xAF0000)
assert len(image) <= parts["games"][0]
assert (Path(__file__).resolve().parents[1] / "main/index.html").read_bytes() + b"\0" in app
if args.jar:
    with zipfile.ZipFile(args.jar) as archive:
        assert archive.testzip() is None
        assert "META-INF/MANIFEST.MF" in archive.namelist()
    assert args.jar.read_bytes() in app
print(f"OK  ESP32-S3  {len(image)} bytes  SHA256 {sha256(image).hexdigest()}")
