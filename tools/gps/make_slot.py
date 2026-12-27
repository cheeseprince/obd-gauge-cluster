#!/usr/bin/env python3
"""Wrap a data file (cameras.bin) in the 16-byte "FKS1" slot header for a flash
data partition. src/gps/data_slot.cpp is the reader. Not needed for normal use: the gauge
downloads and converts the list itself (src/gps/camera_update.cpp).

Usage:
    python3 tools/gps/make_slot.py IN.bin OUT.slot [version]

version defaults to the current Unix time (the device uses the newest valid slot).
Header (little-endian): magic "FKS1", u32 version, u32 length, u32 CRC-32 (zlib) of IN.
"""
import struct
import sys
import time
import zlib

MAX_PAYLOAD = 0x400000 - 16  # each slot is 4 MB (src/gps/gps_app.cpp)


def make_slot(payload, version):
    if not payload:
        raise ValueError("empty payload")
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload {len(payload)} B does not fit a 4 MB slot")
    return struct.pack("<4sIII", b"FKS1", version, len(payload), zlib.crc32(payload) & 0xFFFFFFFF) + payload


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    data = open(sys.argv[1], "rb").read()
    version = int(sys.argv[3]) if len(sys.argv) == 4 else int(time.time())
    out = make_slot(data, version)
    open(sys.argv[2], "wb").write(out)
    print(f"slot version={version} payload={len(data)} B total={len(out)} B crc=0x{zlib.crc32(data) & 0xFFFFFFFF:08X}")
