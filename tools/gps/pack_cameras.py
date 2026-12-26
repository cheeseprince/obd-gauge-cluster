#!/usr/bin/env python3
"""Pack the FlockHopper camera GeoJSON into cameras.bin, with the way each camera faces.

    python3 tools/gps/pack_cameras.py IN.geojson[.gz] OUT.bin
    python3 tools/gps/make_slot.py OUT.bin cameras.slot [version]

The gauge does this itself (src/gps/camera_pack.cpp); this is the reference the host
tests compare it with.

Format "FLK2" (little-endian; read by src/gps/camera_db.cpp):
    Header (36 B):  char magic[4] = "FLK2", u32 count, u32 brandCount, u32 cellCount,
                    i32 cellDegE6 (40000 = 0.04 deg), u32 brandOffset, u32 cellOffset,
                    u32 recordOffset, u32 multiCount
    Brands:         brandCount NUL-terminated UTF-8 strings; index 0 = "Unknown"
    Cells:          cellCount x {u32 cellId, u32 firstRecord}, sorted by cellId
    Records:        count x {i32 latE6, i32 lonE6, u8 brand, u8 dir} (10 B), grouped by cell
                    dir: degrees true / 2 (0..179), 255 = not known, 254 = several: see Multi
    Multi:          multiCount x {u32 record, u8 dir[8]} (12 B), sorted, unused = 255

cellId = (floor((lat+90)/0.04) << 16) | floor((lon+180)/0.04).

Direction 0: four times as many cameras say 0 as say 180, so most zeros are a
default, not a measurement. A lone 0 counts as "not known" unless the compass
letter (directionCardinal) says north too.

Stdlib only. Camera data is ODbL: attribution is on the Cameras page and in docs/GPS.md.
"""
import gzip
import json
import struct
import sys

MAGIC = b"FLK2"
NONE, MULTI = 255, 254
CELL_DEG_E6 = 40000            # 0.04 degrees
HEADER = struct.Struct("<4sIIIiIIII")
RECORD = struct.Struct("<iiBB")
CELL = struct.Struct("<II")
MULTIREC = struct.Struct("<I8B")


def directions(p):
    """Directions a camera faces, as degrees/2, without duplicates. Empty if not known."""
    many = p.get("directions") or []
    if not many:
        d = p.get("direction")
        if d is None or (d == 0 and (p.get("directionCardinal") or "").strip().upper() not in ("N", "NORTH")):
            return ()
        many = [d]
    return tuple(dict.fromkeys(round(d / 2) % 180 for d in many))[:8]


def cell_id(lat, lon):
    """Grid cell for a point. Integer micro-degree maths avoids float edge cases."""
    lat_e6 = round(lat * 1e6) + 90_000_000
    lon_e6 = round(lon * 1e6) + 180_000_000
    return ((lat_e6 // CELL_DEG_E6) << 16) | (lon_e6 // CELL_DEG_E6)


def load_features(path):
    """Read GeoJSON, gzip-compressed or not (sniffs the 1f 8b magic)."""
    raw = open(path, "rb").read()
    if raw[:2] == b"\x1f\x8b":
        raw = gzip.decompress(raw)
    return json.loads(raw)["features"]


def pack(in_path, out_path):
    features = load_features(in_path)

    # Brand table: index 0 is "Unknown" (missing brand); the rest sorted by name.
    names = sorted({(f.get("properties") or {}).get("brand") or "Unknown" for f in features}
                   - {"Unknown"})
    brands = ["Unknown"] + names
    brand_idx = {b: i for i, b in enumerate(brands)}
    if len(brands) > 256:
        raise SystemExit(f"too many brands for a u8 index: {len(brands)}")

    recs = []
    for f in features:
        geom = f.get("geometry") or {}
        if geom.get("type") != "Point":
            continue  # FlockHopper supplies a point even for OSM ways
        lon, lat = geom["coordinates"][:2]
        brand = (f.get("properties") or {}).get("brand") or "Unknown"
        recs.append((cell_id(lat, lon), round(lat * 1e6), round(lon * 1e6), brand_idx[brand],
                     directions(f.get("properties") or {})))
    recs.sort()

    cells = []
    for i, r in enumerate(recs):
        if not cells or cells[-1][0] != r[0]:
            cells.append((r[0], i))

    brand_blob = b"".join(b.encode("utf-8") + b"\0" for b in brands)
    brand_off = HEADER.size
    cell_off = brand_off + len(brand_blob)
    rec_off = cell_off + CELL.size * len(cells)
    multi = [(i, r[4]) for i, r in enumerate(recs) if len(r[4]) > 1]

    with open(out_path, "wb") as out:
        out.write(HEADER.pack(MAGIC, len(recs), len(brands), len(cells), CELL_DEG_E6,
                              brand_off, cell_off, rec_off, len(multi)))
        out.write(brand_blob)
        for c in cells:
            out.write(CELL.pack(*c))
        for _, lat_e6, lon_e6, b, dirs in recs:
            out.write(RECORD.pack(lat_e6, lon_e6, b, MULTI if len(dirs) > 1 else dirs[0] if dirs else NONE))
        for i, dirs in multi:
            out.write(MULTIREC.pack(i, *dirs, *([NONE] * (8 - len(dirs)))))
    size = rec_off + RECORD.size * len(recs) + MULTIREC.size * len(multi)
    return dict(aimed=sum(1 for r in recs if r[4]), multi=len(multi), count=len(recs), brands=len(brands), cells=len(cells), bytes=size)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    stats = pack(sys.argv[1], sys.argv[2])
    print(f"cameras={stats['count']} with direction={stats['aimed']} several={stats['multi']} brands={stats['brands']} cells={stats['cells']} "
          f"bytes={stats['bytes']} ({stats['bytes'] / 1e6:.2f} MB)")
