#!/usr/bin/env python3
"""Pack US time-zone boundaries into data/tz.bin for the device.

Usage:
    python3 tools/gps/pack_tz.py IN.json OUT.bin [tolerance_deg]   (default 0.005, ~500 m)

Input: timezone-boundary-builder "timezones-now" GeoJSON (combined-now.json), release
2026f, https://github.com/evansiroky/timezone-boundary-builder — boundary data is ODbL
(derived from OpenStreetMap). Only the zones in ZONES below are kept; every other
zone is skipped and reported.

Format "TZ01" (little-endian; src/gps/tz_db.cpp is the reader):
    Header (28 B): char magic[4]="TZ01", u32 zoneCount, u32 ringCount, u32 vertexCount,
                   u32 zoneOffset, u32 ringOffset, u32 vertexOffset
    Zones:   zoneCount x {i16 stdOffsetMin, u8 dstRule (0 none, 1 US), char std[5], char dst[5]} (13 B)
    Rings:   ringCount x {u8 zone, u8 pad[3], i32 minLatE6, maxLatE6, minLonE6, maxLonE6,
                          u32 firstVertex, u32 count} (28 B)
    Vertices: vertexCount x {i32 latE6, i32 lonE6}

A point is in a zone when it crosses an odd number of that zone's ring edges (even-odd
rule over outer rings and holes together), so holes need no flag.
"""
import json
import math
import struct
import sys

# tzid -> (standard offset minutes, DST rule, std abbreviation, DST abbreviation).
# "now" merges zones with identical current rules, so these few cover the US and its borders.
ZONES = {
    "America/Los_Angeles": (-480, 1, "PST", "PDT"),
    "America/Denver":      (-420, 1, "MST", "MDT"),
    "America/Phoenix":     (-420, 0, "MST", "MST"),   # Arizona: no DST
    "America/Chicago":     (-360, 1, "CST", "CDT"),
    "America/New_York":    (-300, 1, "EST", "EDT"),
    "America/Anchorage":   (-540, 1, "AKST", "AKDT"),
    "America/Adak":        (-600, 1, "HST", "HDT"),
    "Pacific/Honolulu":    (-600, 0, "HST", "HST"),
    "America/Caracas":     (-240, 0, "AST", "AST"),   # merged zone incl. Puerto Rico / USVI
    "America/Halifax":     (-240, 1, "AST", "ADT"),   # Canadian Maritimes, near Maine
    "America/Mexico_City": (-360, 0, "CST", "CST"),   # Mexico dropped DST in 2022
}
BOX = (15.0, 72.0, -180.0, -60.0)  # lat min/max, lon min/max: US plus its borders

HEADER = struct.Struct("<4sIIIIII")
ZONE = struct.Struct("<hB5s5s")
RING = struct.Struct("<B3xiiiiII")
VERT = struct.Struct("<ii")


def simplify(pts, tol):
    """Iterative Douglas-Peucker on (lon, lat) tuples; tol in degrees (0 = keep all)."""
    if tol <= 0 or len(pts) < 4:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        a, b = stack.pop()
        ax, ay = pts[a]
        bx, by = pts[b]
        dx, dy = bx - ax, by - ay
        length = math.hypot(dx, dy)
        best, best_i = -1.0, -1
        for i in range(a + 1, b):
            px, py = pts[i]
            d = abs(dy * (px - ax) - dx * (py - ay)) / length if length else math.hypot(px - ax, py - ay)
            if d > best:
                best, best_i = d, i
        if best > tol:
            keep[best_i] = True
            stack += [(a, best_i), (best_i, b)]
    return [p for p, k in zip(pts, keep) if k]


def pack(in_path, out_path, tol=0.005):
    features = json.load(open(in_path))["features"]
    zone_names = [n for n in ZONES if any(f["properties"]["tzid"] == n for f in features)]
    zone_idx = {n: i for i, n in enumerate(zone_names)}
    skipped = sorted({f["properties"]["tzid"] for f in features} - set(zone_names))

    rings, verts = [], []
    for f in features:
        name = f["properties"]["tzid"]
        if name not in zone_idx:
            continue
        g = f["geometry"]
        polys = g["coordinates"] if g["type"] == "MultiPolygon" else [g["coordinates"]]
        for poly in polys:
            outer = poly[0]
            lats = [p[1] for p in outer]
            lons = [p[0] for p in outer]
            if max(lats) < BOX[0] or min(lats) > BOX[1] or max(lons) < BOX[2] or min(lons) > BOX[3]:
                continue  # nowhere near the US
            if tol > 0 and max(lons) - min(lons) < 3 * tol and max(lats) - min(lats) < 3 * tol:
                continue  # a speck smaller than the simplification: drop
            for ring in poly:
                pts = simplify([(p[0], p[1]) for p in ring], tol)
                if len(pts) < 4:
                    continue
                e6 = [(round(lat * 1e6), round(lon * 1e6)) for lon, lat in pts]
                rings.append((zone_idx[name],
                              min(p[0] for p in e6), max(p[0] for p in e6),
                              min(p[1] for p in e6), max(p[1] for p in e6),
                              len(verts), len(e6)))
                verts.extend(e6)

    zone_off = HEADER.size
    ring_off = zone_off + ZONE.size * len(zone_names)
    vert_off = ring_off + RING.size * len(rings)
    with open(out_path, "wb") as out:
        out.write(HEADER.pack(b"TZ01", len(zone_names), len(rings), len(verts), zone_off, ring_off, vert_off))
        for n in zone_names:
            std_min, rule, std_abbr, dst_abbr = ZONES[n]
            out.write(ZONE.pack(std_min, rule, std_abbr.encode(), dst_abbr.encode()))
        for r in rings:
            out.write(RING.pack(*r))
        for lat_e6, lon_e6 in verts:
            out.write(VERT.pack(lat_e6, lon_e6))
    size = vert_off + VERT.size * len(verts)
    return dict(zones=len(zone_names), rings=len(rings), vertices=len(verts), bytes=size, skipped=skipped)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    s = pack(sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) == 4 else 0.005)
    print(f"zones={s['zones']} rings={s['rings']} vertices={s['vertices']} bytes={s['bytes']} "
          f"({s['bytes'] / 1024:.0f} KB); skipped {len(s['skipped'])} non-US zones")
