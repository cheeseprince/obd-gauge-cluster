#!/usr/bin/env python3
"""CI guard — keep real VIN data out of the repository.

Allowlist only: the sole 17-char VIN-shaped tokens permitted anywhere in tracked
files are the synthetic test VINs in ALLOWED_VINS (…123456 / …000000 style, no
relation to any real vehicle). Any other VIN-shaped token fails CI — so a real
VIN pasted anywhere is caught, and this file stores NOTHING derived from a real
VIN. (An earlier version also pinned SHA-256 hashes of specific real fragments,
but SHA-256 of a 6-digit serial is brute-forced instantly, so those hashes were
themselves a small leak — the allowlist needs no such data.)

ENCODINGS COVERED, and the ones that are not. A guard is only as good as its
patterns, so they are stated rather than implied:

  CAUGHT  bare ASCII token                     1GT0123456789ABCD
  CAUGHT  separator-wrapped                    log_1GT0123456789ABCD_drive.csv
          (word boundaries treat `_` and `-` as separators, not as VIN chars)
  CAUGHT  hex-encoded                          314754303132...
  NOT     split across whitespace              "1GT01234 56789ABCD"
  NOT     base64/other re-encodings, or a VIN reassembled from fragments

EVERY EXAMPLE ABOVE IS AN ALLOWLISTED SYNTHETIC, and must stay that way. A real
VIN was used here once (commit dcbc093) and reached the public repo, because at
that time this file exempted itself from scanning. It no longer does.

WHY HEX MATTERS. tools/obd_scan stores every sweep reply as `payload_hex`, and
the 22F1xx block covers 22F190 -- the J1979 DID whose value IS the VIN. So the
scanner's own natural output encoding for a VIN is hex, which the original
ASCII-only pattern could never see. Detection is structural rather than a blanket
hex sweep: a run of hex is decoded and kept only if it yields VIN-shaped ASCII.
A SHA-256 digest decodes to random bytes, so digests do not false-positive.

Run from anywhere in the repo:  python3 scripts/check_no_pii.py
Exit 0 = clean, 1 = a violation (prints file + the offending token).
"""
import re
import subprocess
import sys
import pathlib

# Synthetic test VINs — the ONLY VIN-shaped 17-char tokens allowed in the tree.
ALLOWED_VINS = {
    "1GT0123456789ABCD",   # GM (test_vin, framework)
    "1D70P2800A2345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70R380062345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70S280062345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70T2800B2345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70U180062345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70U1800B2345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70U480072345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70V180092345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1D70W1800A2345678",   # pre-2013 Dodge Ram sweep, synthetic (test_vin)
    "1FT7W2BT0N2345678",   # Ford F-250 6.7 (test_vin)
    "1FT8W3BT0N2345678",   # Ford F-350 6.7 (test_vin)
    "3FT7W2BT0N2345678",   # Ford F-250 6.7, 3FT WMI (test_vin)
    "1FT7X2BT0N2345678",   # Ford non-Super-Duty negative (test_vin)
    "1FT7W2B90N2345678",   # Ford non-6.7 negative (test_vin)
    "1FT9W2BT0N2345678",   # Ford bad vin[3] negative (test_vin)
    # Ford Super Duty 6.7 model-year gate (test_vin). Same synthetic ...2345678
    # tail as the rows above; only vin[9], the model-year code, varies, because
    # the ford_sd_67 profile is gated on the 10R140 years (L..T = 2020-2026).
    "1FT7W2BT0L2345678",   # 2020 (L) — first 10R140 year, inside the gate
    "1FT8W3BT0M2345678",   # 2021 (M) — the model year actually scanned
    "1FT7W2BT0K2345678",   # 2019 (K) — 6R140, must fall to Standard+
    # Ford Super Duty PROFILE-gate coverage (test_vin), added 2026-08-13 with
    # the cab/axle fix. Same synthetic ...2345678 tail; vin[4] is the cab
    # (F/W/X), vin[5] the series, vin[6] the axle+drive, vin[7] the engine.
    "1FT8F2AT0N2345678",   # F-250 Regular Cab, SRW 4x2 — the old gate rejected it
    "1FT8X4HT0N2345678",   # F-450 SuperCab, dually 4WD — ditto
    "1FT8W5DT0N2345678",   # F-550 Crew Cab, dually 4WD — ditto
    "1FT8W3B60N2345678",   # 6.2L V8 — gas, must NOT get the diesel profile
    "1FT8W3BN0N2345678",   # 7.3L V8 — gas, must NOT get the diesel profile
    "1FT8W6BT0N2345678",   # F-600 (vin[5]='6') — Class 6, fails closed
    "1FT8W3BT0K2345678",   # 2019 (K) Crew/SRW/4WD — 6R140, still excluded
    # Pre-2010 Super Duty (VEH-12, added 2026-08-13). A different VDS era: the
    # series is still vin[5] but the engine alphabet is P/R/5/Y, and the model
    # year is a DIGIT (2001-2009) rather than a letter.
    "1FTWW31P062345678",   # 2006 F-350 6.0L Power Stroke
    "1FTWW31P072345678",   # 2007 F-350 6.0L — last 6.0L year
    "1FTSW21P052345678",   # 2005 F-250 6.0L
    "1FTWW31R082345678",   # 2008 F-350 6.4L Power Stroke
    "3FTWW31R092345678",   # 2009 F-350 6.4L, Mexico-built WMI
    "1FTWW315062345678",   # 2006 F-350 5.4L V8 — gas, same era
    # 1FD is the F-450/F-550 (and F-350 chassis-cab) WMI, missing until now.
    "1FDXW47P062345678",   # 2006 F-450 6.0L
    "1FDXW57R082345678",   # 2008 F-550 6.4L
    "1FD8W4BT0N2345678",   # 2022 F-450 6.7L — the modern gap this closed
    # GM T1XX light duty 2019-2021 (VEH-12, added 2026-08-13). Tonnage is
    # vin[5]: ABCDEFG=1500, LMNPR=2500, STUVW=3500. vin[3] varies on purpose in
    # these rows -- it carries cab/drive, not tonnage, and must not be gated.
    "1GT09CED5LZ345678",   # 2020 Sierra 1500 5.3L — was misnamed "Sierra HD"
    "1GT39CED5LZ345678",   # same, different vin[3]
    "1GTU9CED5LZ345678",   # same, LD-shaped vin[3]
    "1GTU8CET5KZ345678",   # 2019 Sierra 1500 3.0L Duramax LM2
    "1GTU9CEL5MZ345678",   # 2021 Sierra 1500 6.2L
    "1GCU9CEK5LZ345678",   # 2020 Silverado 1500 2.7L turbo
    "3GTU9CEH5LZ345678",   # 2020 Sierra 1500 4.3L V6, Mexico-built
    "1GT09CED5N2345678",   # HD-shaped, 1500 tonnage, MY2022 — must fail closed
    "1GT49PEY0L2345678",   # 2020 Sierra HD 2500 — must still be found
    "1GT49TEY0P2345678",   # 2023 Sierra HD 3500 — tonnage STUVW
    # GM K2XX pickups 2014-2018 (VEH-12). Tonnage is vin[5], per-MAKE, and the
    # alphabet changes between MY2015 and MY2016 — these pin exactly that.
    "1GCUKP0C5F2345678",   # 2015 Silverado 1500
    "1GCUKU0C5F2345678",   # 2015 Silverado 2500 — U is 1500 on a GMC
    "1GCUKZ0C5F2345678",   # 2015 Silverado 3500
    "1GTU220C5F2345678",   # 2015 Sierra 3500
    "1GTU2L0C5H2345678",   # 2017 Sierra 1500 — alphabet changed at MY2016
    "1GTU2T0C5F2345678",   # 2015 Sierra 1500 — T=1500 in the early K2XX years
    "1GTU2T0C5H2345678",   # K2XX test VIN
    "1GTU2W0C5H2345678",   # 2017 Sierra 3500 — W was 1500 in 2015
    "1GTU2X0C5F2345678",   # 2015 Sierra 2500
    "3GCUKP0C5J2345678",   # 2018 Silverado 1500, Mexico-built
    # GM GMT900 pickups (VEH-12). A THIRD tonnage alphabet, colliding with
    # K2XX across the platform boundary: Chevy 'U' is 1500 here, 2500 there.
    "1GCNKP0A5A2345678",
    "1GCNKP0A5B2345678",
    "1GCNKU0A5B2345678",
    "1GCNKV0A5B2345678",
    "1GCNKY0A5B2345678",
    "1GCNKZ0A5B2345678",
    "1GTN230A5B2345678",
    "1GTN2T0A5A2345678",
    "1GTN2T0A5B2345678",
    "1GTN2Y0A5B2345678",
    "1GTN2Z0A5B2345678",
    "1FT7W2BT0V2345678",   # 2027 (V) — unverified year, must fail closed
    "1FT9W4BT0M2345678",   # F-450 2021 — the series digit is not gated
    "WAU0123456789ABCD",   # Audi
    "WAU0123456789ABCE",   # Audi (variant)
    "WA10123456789ABCD",   # Audi (WA1 WMI-case test)
    "WBA0123456789ABCD",   # BMW
    "1FT0123456789ABCD",   # Ford
    "JHM0123456789ABCD",   # Honda (unknown-WMI test)
    "3GT0123456789ABCD",   # GM (3GT WMI-case test)
    # GM 1500 engine-discriminator tests (test_vin). Synthetic: a real GM VIN has
    # a model-year letter at position 10 and a 6-digit sequential tail, never a
    # "012345678" run. Positions that matter to the test are vin[3], vin[4] and
    # vin[7]; everything after is filler.
    "3GTUUEE80S2345678",   # GM 1500, LZ0 3.0 diesel  -> gm_sierra_lz0
    "1GTUUEE80S2345678",   # GM 1500, LZ0 3.0 diesel  -> gm_sierra_lz0 (1GT WMI)
    "3GTUUEED0S2345678",   # GM 1500, L84 5.3 gas     -> nullptr
    "3GTUUEEL0S2345678",   # GM 1500, L87 6.2 gas     -> nullptr
    "3GTUUEEK0S2345678",   # GM 1500, L3B 2.7 gas     -> nullptr
    "3GTU8EEE0S2345678",   # Sierra HD (vin[4]='8')   -> nullptr
    # BMW F10 discriminator tests (test_vin). vin[5] is the model digit.
    "WBAFR7C5012345678",   # F10 535i RWD             -> bmw_f10_535i
    "WBAFU7C5012345678",   # F10 535i xDrive          -> bmw_f10_535i
    "WBAFR1C5012345678",   # F10 528i (also 3.0 I6)   -> nullptr
    "WBAFR9C5012345678",   # F10 550i 4.4 V8          -> nullptr
    # Audi Q5 discriminator tests. vin[4] = Q5 vs SQ5, vin[7] = model line.
    "WA1ANAFY012345678",   # Q5 2.0T                  -> audi_q5
    "WA1BNAFY012345678",   # Q5 2.0T, other trim      -> audi_q5
    "WA1A4AFY012345678",   # SQ5 3.0 V6               -> nullptr
    "WA1ANAF1012345678",   # Q8                       -> nullptr
    "WA1ANAF7012345678",   # Q7                       -> nullptr
    # Nissan Frontier discriminator tests. Synthetic: all-zero serials (test_vin).
    "1N6ED1EK0N0000000",   # Frontier 2022 -> nissan_frontier
    "1N6ED1EJ0P0000000",   # Frontier 2023 -> nissan_frontier
    "1N6ED1CM0R0000000",   # Frontier 2024 -> nissan_frontier
    "1N6ED1CL0S0000000",   # Frontier 2025 -> nissan_frontier
    "1N6ED1EK0T0000000",   # Frontier 2026 -> nissan_frontier
    "1N6AA1EE0P0000000",   # Titan -> nullptr
    "1N6ED1EK0M0000000",   # 2021, old body -> nullptr
    "1N6ED1EK0V0000000",   # 2027, unverified -> nullptr
    "1N6ED10K0T0000000",   # digit at the cab position -> nullptr
    "1N6ED0EK0T0000000",   # near miss -> nullptr
    "5N1ED1EK0T0000000",   # other Nissan WMI -> nullptr
    "1N60123456789ABCD",   # synthetic (test_catalog)
    # Jeep Wagoneer discriminator tests. vin[7] = engine.
    "1C4SJVBT0N2345678",   # Wagoneer 5.7 Hemi        -> jeep_ws
    "1C4SJVBP0N2345678",   # Wagoneer 3.0 Hurricane   -> nullptr
    "1C4SJVBJ0N2345678",   # Wagoneer 6.4 V8          -> nullptr
    "1C4SJVET0N2345678",   # Grand Wagoneer           -> nullptr
    "1C4SJXBT0N2345678",   # Wrangler                 -> nullptr
    "1C4SFVBT0N2345678",   # Ducato van               -> nullptr
    # Model-year gate tests (test_vin). vin[9] is VIN position 10, the model
    # year: N=2022, P=2023, S=2025, T=2026, V=2027, B=2011.
    "3GTUUEE80P2345678",   # GM LZ0 MY2023                -> gm_sierra_lz0
    "3GTUUEE80T2345678",   # GM LZ0 MY2026                -> gm_sierra_lz0
    "3GTUUEE80V2345678",   # GM MY2027, unverified year   -> nullptr (fails closed)
    "1GCNHEE80B2345678",   # 2011 Express van 6.6 Duramax -> nullptr
    "1C4SJVBT0P2345678",   # Wagoneer 5.7 MY2023          -> jeep_ws
    "1C4SJVBT0T2345678",   # MY2026 is Grand Wagoneer     -> nullptr
    "1J4SJVBT0N2345678",   # 1J4 is not a Wagoneer WMI    -> nullptr
    "1C40123456789ABCD",   # synthetic (test_vin)
    "1C6SJ6FT0L2345678",   # synthetic (test_vin)
    "1C6SR2FL0L2345678",   # synthetic (test_vin)
    "1C6SR4FL0L2345678",   # synthetic (test_vin)
    "1C6SR6FJ0L2345678",   # synthetic (test_vin)
    "1C6SR6FT0C2345678",   # synthetic (test_vin)
    "1C6SR6FT0L2345678",   # synthetic (test_vin)
    "1FT7A2A60N2345678",   # synthetic (test_vin)
    "1FT7A2AN0N2345678",   # synthetic (test_vin)
    "1FT7W2BT0A2345678",   # synthetic (test_vin)
    "1FT7W2BT0T2345678",   # synthetic (test_vin)
    "1FTAA2AT0N2345678",   # synthetic (test_vin)
    "1FTAA4AT0N2345678",   # synthetic (test_vin)
    "1FTAA5AT0N2345678",   # synthetic (test_vin)
    "1FTFW1ET0L2345678",   # synthetic (test_vin)
    "1FTZZ3ZT0N2345678",   # synthetic (test_vin)
    "1GC49PE70N2345678",   # synthetic (test_vin)
    "1GCUUEEK0S2345678",   # synthetic (test_vin)
    "1GT49PEY0N2345678",   # synthetic (test_vin)
    "1GT49PEY0S2345678",   # synthetic (test_vin)
    "1GTUUEED0S2345678",   # synthetic (test_vin)
    "3C6SR6FG0L2345678",   # synthetic (test_vin)
    # Not a VIN: an Arduino-ESP32 function name that happens to be 17 letters (src/buzzer.cpp).
    "LEDCATTACHCHANNEL",
}

# A VIN token excludes I/O/Q; a hex hash never has a letter past A-F, so requiring
# one letter in G–Z (minus I/O/Q) separates real VIN tokens from SHA digests and
# other 17-char hex/base blobs. Case-INSENSITIVE: a real VIN committed in
# lowercase must still be caught (the tokens are upper()'d before the allowlist
# check below).
# \b-anchored so only a STANDALONE 17-char token matches, not a 17-char window
# inside a longer run (e.g. the base64 of the OTA public key in ota_pubkey.h).
# NOT \b: `_` is a word character, so \b never fires inside
# `log_<VIN>_drive.csv` and a VIN in a filename-shaped string sailed through.
# Requiring a non-alphanumeric neighbour keeps the original protection -- a
# 17-char window inside a longer alphanumeric run (the base64 OTA public key in
# ota_pubkey.h) still does not match -- while treating `_`/`-`/`.` as separators.
VIN_RE = re.compile(r"(?<![A-Z0-9])[A-HJ-NPR-Z0-9]{17}(?![A-Z0-9])", re.IGNORECASE)
VIN_LETTER = re.compile(r"[G-HJ-NPR-Z]", re.IGNORECASE)
VIN_EXACT = re.compile(r"[A-HJ-NPR-Z0-9]{17}", re.IGNORECASE)
# 34 hex chars = 17 ASCII bytes. Scanned two-char (one-byte) steps, because a
# VIN inside a longer reply does not have to start on the run's first byte.
HEX_RUN = re.compile(r"[0-9A-Fa-f]{34,}")


def _allowed_hex():
    return {v.encode().hex().upper() for v in ALLOWED_VINS}


def vin_tokens(text: str):
    """Every non-allowlisted VIN-shaped token in `text`, ASCII or hex-encoded.

    Pure and importable so the guard itself can be tested -- it is a required CI
    check protecting the leak class that forced two repo recreates, and until
    2026-08-16 nothing verified it.
    """
    hits = []
    for m in VIN_RE.finditer(text):
        tok = m.group(0)
        if VIN_LETTER.search(tok) and tok.upper() not in ALLOWED_VINS:
            hits.append(tok)
    allowed_hex = _allowed_hex()
    for m in HEX_RUN.finditer(text):
        run = m.group(0)
        for i in range(0, len(run) - 33, 2):
            chunk = run[i:i + 34]
            if chunk.upper() in allowed_hex:
                continue
            try:
                decoded = bytes.fromhex(chunk).decode("ascii")
            except (ValueError, UnicodeDecodeError):
                continue
            if VIN_EXACT.fullmatch(decoded) and VIN_LETTER.search(decoded) \
                    and decoded.upper() not in ALLOWED_VINS:
                hits.append(f"{decoded} (hex-encoded)")
    return hits
SKIP_SUFFIX = {".png", ".jpg", ".jpeg", ".pdf", ".bin", ".sig", ".stl",
               ".ico", ".gz", ".zip", ".woff", ".woff2", ".ttf"}


def tracked_files(root: str):
    out = subprocess.check_output(["git", "-C", root, "ls-files", "-z"])
    for raw in out.split(b"\0"):
        if not raw:
            continue
        p = pathlib.Path(root) / raw.decode()
        if p.suffix.lower() in SKIP_SUFFIX:
            continue
        yield p


def main() -> int:
    root = subprocess.check_output(
        ["git", "rev-parse", "--show-toplevel"], text=True).strip()
    violations = []
    for p in tracked_files(root):
        # THE GUARD SCANS ITSELF. It used to exempt itself, which was harmless
        # while it held only an allowlist -- but the exemption meant the one file
        # the guard could not inspect was the one most likely to accumulate
        # VIN-shaped examples. On 2026-08-16 a docstring added a REAL VIN as an
        # illustration and the guard reported OK; CI agreed, and it reached the
        # public repo. Nothing about the allowlist needs the exemption: every
        # permitted VIN passes by definition, so scanning itself costs nothing
        # and closes the blind spot for good.
        try:
            text = p.read_text(errors="ignore")
        except OSError:
            continue
        for tok in vin_tokens(text):
            violations.append((str(p.relative_to(root)),
                               f"non-allowlisted VIN token {tok!r}"))

    if violations:
        print("VIN/PII guard FAILED:")
        for path, reason in sorted(set(violations)):
            print(f"  {path}: {reason}")
        print("\nOnly the synthetic test VINs in ALLOWED_VINS may appear. "
              "Never commit real VIN data (add a new synthetic VIN to the "
              "allowlist if you need another test value).")
        return 1
    print("VIN/PII guard OK — only synthetic test VINs present.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
