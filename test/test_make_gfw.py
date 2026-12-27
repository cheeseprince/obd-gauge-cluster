"""tools/make_gfw.py: the file it makes is the one src/fw_package.h reads, and a real
openssl signature survives the trip. Skips the signature part if openssl is missing."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from make_gfw import SLOT, make_gfw  # noqa: E402


def refused(image, sig):
    try:
        make_gfw(image, sig)
    except ValueError:
        return True
    return False


image = b"\xe9" + bytes(range(256)) * 40
gfw = make_gfw(image, b"\x30" + b"s" * 69)
assert gfw[:-80] == image and gfw[-4:] == b"GFW1" and gfw[-8] == 70 and gfw[-7:-4] == b"\0\0\0"
assert refused(b"MZ" + image, b"s" * 70), "not a firmware image"
assert refused(b"\xe9" * (SLOT + 1), b"s" * 70), "too large"
assert refused(image, b"s" * 73) and refused(image, b""), "not a signature"

if shutil.which("openssl"):
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)

        def ssl(*args):
            return subprocess.run(["openssl", *args], cwd=d, capture_output=True).returncode == 0

        assert ssl("ecparam", "-genkey", "-name", "prime256v1", "-noout", "-out", "k.pem")
        assert ssl("ec", "-in", "k.pem", "-pubout", "-out", "p.pem")
        (d / "i").write_bytes(image)
        assert ssl("dgst", "-sha256", "-sign", "k.pem", "-out", "s", "i")
        gfw = make_gfw(image, (d / "s").read_bytes())
        (d / "i2").write_bytes(gfw[:-80])
        (d / "s2").write_bytes(gfw[-80:][:gfw[-8]])
        assert ssl("dgst", "-sha256", "-verify", "p.pem", "-signature", "s2", "i2"), "signature lost"
print("test_make_gfw.py: ALL PASS")
