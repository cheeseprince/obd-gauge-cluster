#!/usr/bin/env python3
"""Put a firmware image and its signature together in one file for "Update from file".

    python3 tools/make_gfw.py firmware.bin firmware.sig OUT.gfw

The signature is ECDSA P-256 over the image, DER, as `openssl dgst -sha256 -sign` makes
it. This script never sees the key: .github/workflows/release.yml signs. The layout is
described in src/fw_package.h, which reads it.
"""
import sys

SLOT = 0x330000          # one firmware slot


def make_gfw(image, sig):
    if image[:1] != b"\xe9" or len(image) > SLOT:
        raise ValueError("not a firmware image that fits the gauge")
    if not 8 <= len(sig) <= 72:
        raise ValueError(f"not a P-256 signature: {len(sig)} bytes")
    return image + sig.ljust(72, b"\0") + bytes([len(sig), 0, 0, 0]) + b"GFW1"


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    out = make_gfw(open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read())
    open(sys.argv[3], "wb").write(out)
    print(f"{sys.argv[3]}: {len(out)} bytes")
