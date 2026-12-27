#!/usr/bin/env python3
"""Build the gauge's street map files (one .FKM per 1-degree square) from OpenStreetMap.

    tools/map/build_state.sh delaware        # the easy way: downloads, then runs both steps

    python3 tools/map/build_map.py extract WORK.gpkg REGION.osm.pbf [MORE.osm.pbf ...]
    python3 tools/map/build_map.py tiles WORK.gpkg WATER.shp OUTDIR [--workers N] [--bbox W S E N]

`extract` keeps only what the map draws. `tiles` writes N40W075.FKM and so on; copy
OUTDIR to a folder named "map" on the card. WATER.shp is osmdata.openstreetmap.de
"water-polygons-split-4326": OSM stores the sea and large bays only as coastline.
src/gps/map_store.h is the reader and documents the format. Data: OpenStreetMap
contributors, ODbL. Needs GDAL's Python module and ogr2ogr. About 0.5 GB RAM per
worker in a dense city square.
"""
import argparse
import math
import os
import struct
import subprocess
import sys
import tempfile
import time
import unicodedata
from collections import defaultdict
from multiprocessing import Pool

from osgeo import gdal, ogr

gdal.UseExceptions()
ogr.UseExceptions()

PARK, FOREST, WATER, PARKING, BUILDING = 1, 2, 3, 4, 5
STREAM, TRACK, MINOR, TERTIARY, SECONDARY, PRIMARY, TRUNK, MOTORWAY, SERVICE = range(16, 25)
ROADS = {"motorway": MOTORWAY, "trunk": TRUNK, "primary": PRIMARY, "secondary": SECONDARY, "tertiary": TERTIARY,
         "unclassified": MINOR, "residential": MINOR, "living_street": MINOR, "track": TRACK, "service": SERVICE}
ROADS.update({k + "_link": min(ROADS[k], TERTIARY) for k in ("motorway", "trunk", "primary", "secondary", "tertiary")})
CELLS = (50, 25, 100)     # cells per degree: level 0 (all roads), 1 (major roads), 2 (close-up details)
DETAILS = {PARKING, BUILDING, SERVICE}   # level 2 only
UNITS = 4096
TOLERANCE = (1.2e-5, 7e-5, 7e-6)  # simplification in degrees: about 1.3 m, 8 m and 0.8 m
MIN_BUILDING = 3.5e-9     # square degrees, about 35 m2: leaves out garden sheds
LEVEL1_MIN_AREA = 4e-7    # square degrees, about 4000 m2: smaller areas are specks at the 1 mile range

CONF = """closed_ways_are_polygons=landuse,leisure,natural,boundary,waterway=riverbank,building,amenity
attribute_name_laundering=no
[points]
osm_id=yes
[lines]
osm_id=yes
attributes=highway,name,ref,waterway,tunnel
[multipolygons]
osm_id=yes
osm_way_id=yes
attributes=name,natural,waterway,landuse,leisure,boundary,building,amenity,parking
[multilinestrings]
osm_id=yes
[other_relations]
osm_id=yes
"""


AREAS = ("natural IN ('water','wood') OR waterway='riverbank' OR "
         "landuse IN ('reservoir','forest','recreation_ground') OR "
         "leisure IN ('park','nature_reserve','golf_course') OR "
         "boundary IN ('national_park','protected_area') OR "
         "(building IS NOT NULL AND building <> 'no') OR "
         "(amenity='parking' AND (parking IS NULL OR parking <> 'underground'))")


def extract(out, pbfs):
    if os.path.exists(out):          # our own work file from an earlier run
        os.remove(out)
    roads = ",".join(f"'{r}'" for r in ROADS)
    with tempfile.NamedTemporaryFile("w", suffix=".ini") as f:
        f.write(CONF)
        f.flush()
        base = ["ogr2ogr", "-f", "GPKG", "--config", "OSM_CONFIG_FILE", f.name, "--config", "OSM_MAX_TMPFILE_SIZE",
                "8000", "--config", "OGR_SQLITE_SYNCHRONOUS", "OFF", "-gt", "200000"]
        for i, pbf in enumerate(pbfs):
            # The first region creates the file, the others are added to it.
            lines, areas = ([], ["-update"]) if i == 0 else (["-update", "-append"],) * 2
            subprocess.run(base + lines + [out, pbf, "lines", "-nln", "lines", "-where",
                           f"highway IN ({roads}) OR waterway IN ('river','canal','stream')"], check=True)
            subprocess.run(base + areas + [out, pbf, "multipolygons", "-nln", "areas", "-nlt", "PROMOTE_TO_MULTI",
                           "-where", AREAS], check=True)


ABBREV = {"Street": "St", "Avenue": "Ave", "Boulevard": "Blvd", "Road": "Rd", "Drive": "Dr", "Lane": "Ln",
          "Court": "Ct", "Place": "Pl", "Highway": "Hwy", "Parkway": "Pkwy", "Expressway": "Expy", "Freeway": "Fwy",
          "Circle": "Cir", "Terrace": "Ter", "North": "N", "South": "S", "East": "E", "West": "W", "Mount": "Mt"}


def label(kind, name, ref):
    """Text drawn along the road: a route number for highways, else the name shortened."""
    if kind >= TRUNK and ref:
        name = ref.split(";")[0]
    if not name:
        return b""
    words = name.split()
    out = []
    for i, w in enumerate(words):
        # Shorten a direction only at either end, a street type only at the end ("Avenue of the Giants").
        edge = i == len(words) - 1 or (i == 0 and w in ("North", "South", "East", "West", "Mount"))
        out.append(ABBREV.get(w, w) if edge and len(words) > 1 else w)
    if len(out) > 2 and out[-1] in ("N", "S", "E", "W"):
        out[-2] = ABBREV.get(out[-2], out[-2])
    s = unicodedata.normalize("NFKD", " ".join(out)).encode("ascii", "ignore")
    return s if len(s) <= 31 else s[:30].rsplit(b" ", 1)[0]


def varint(b, v):
    while v > 127:
        b.append(v & 127 | 128)
        v >>= 7
    b.append(v)


def put_ring(b, pts):
    varint(b, len(pts))
    x = y = 0
    for px, py in pts:
        dx, dy = px - x, py - y
        varint(b, dx << 1 if dx >= 0 else (-dx << 1) - 1)
        varint(b, dy << 1 if dy >= 0 else (-dy << 1) - 1)
        x, y = px, py


def quantize(pts, lon0, lat0, per):
    k = per * UNITS
    out = []
    for p in pts:
        q = (round((p[0] - lon0) * k), round((p[1] - lat0) * k))
        if not out or q != out[-1]:
            out.append(q)
    return out


def box(x0, y0, x1, y1):
    r = ogr.Geometry(ogr.wkbLinearRing)
    for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1), (x0, y0)):
        r.AddPoint_2D(x, y)
    g = ogr.Geometry(ogr.wkbPolygon)
    g.AddGeometry(r)
    return g


def split(g, per, x0, y0, x1, y1, emit):
    """Cut g into cells [x0, x1) x [y0, y1) (cell numbers), halving so big shapes stay cheap."""
    w, e, s, n = g.GetEnvelope()
    x0, x1 = max(x0, math.floor(w * per)), min(x1, math.floor(e * per) + 1)
    y0, y1 = max(y0, math.floor(s * per)), min(y1, math.floor(n * per) + 1)
    if x0 >= x1 or y0 >= y1:
        return
    m = 6 / UNITS             # small overlap, so neighbouring tiles leave no hairline gap
    if w < (x0 - m) / per or e > (x1 + m) / per or s < (y0 - m) / per or n > (y1 + m) / per:
        try:
            g = g.Intersection(box((x0 - m) / per, (y0 - m) / per, (x1 + m) / per, (y1 + m) / per))
        except RuntimeError:  # invalid shape in the source data: repair and retry once
            try:
                g = g.MakeValid().Intersection(box((x0 - m) / per, (y0 - m) / per, (x1 + m) / per, (y1 + m) / per))
            except (RuntimeError, AttributeError):
                return
        if g is None or g.IsEmpty():
            return
    if x1 - x0 == 1 and y1 - y0 == 1:
        emit(x0, y0, g)
    elif x1 - x0 >= y1 - y0:
        c = (x0 + x1) // 2
        split(g, per, x0, y0, c, y1, emit)
        split(g, per, c, y0, x1, y1, emit)
    else:
        c = (y0 + y1) // 2
        split(g, per, x0, y0, x1, c, emit)
        split(g, per, x0, c, x1, y1, emit)


def parts(g, dim):
    """Simple polygons (dim 2) or lines (dim 1) inside any geometry."""
    t = ogr.GT_Flatten(g.GetGeometryType())
    if t == (ogr.wkbPolygon if dim == 2 else ogr.wkbLineString):
        yield g
    elif g.GetGeometryCount() and t != ogr.wkbPolygon:
        for i in range(g.GetGeometryCount()):
            yield from parts(g.GetGeometryRef(i), dim)


def merge(lines):
    """Join pieces of the same road end to end, so its name has room."""
    ends = defaultdict(list)
    for i, l in enumerate(lines):
        ends[l[0]].append(i)
        ends[l[-1]].append(i)
    used, out = set(), []
    for i in range(len(lines)):
        if i in used:
            continue
        used.add(i)
        cur = list(lines[i])
        for _ in range(2):
            while True:
                nxt = [j for j in ends[cur[-1]] if j not in used]
                if len(ends[cur[-1]]) != 2 or not nxt:
                    break
                j = nxt[0]
                used.add(j)
                l = lines[j]
                cur += l[1:] if l[0] == cur[-1] else l[-2::-1]
            cur.reverse()
        out.append(cur)
    return out


def area_kind(f):
    if f["building"] and f["building"] != "no":
        return BUILDING
    if f["amenity"] == "parking":
        return PARKING
    if f["natural"] == "water" or f["waterway"] == "riverbank" or f["landuse"] == "reservoir":
        return WATER
    if f["natural"] == "wood" or f["landuse"] == "forest":
        return FOREST
    return PARK


def square(job):
    """Build one 1-degree file. Returns (name, bytes, seconds) or None if there is nothing there."""
    gpkg, water, outdir, lat, lon, version = job
    t0 = time.time()
    areas = [defaultdict(list) for _ in CELLS]                         # level -> cell -> [(kind, rings)]
    lines = [defaultdict(lambda: defaultdict(list)) for _ in CELLS]  # level -> cell -> (kind, name) -> [points]

    def add_area(kind, g):
        if kind == BUILDING and g.GetArea() < MIN_BUILDING:
            return
        for lv in (2,) if kind in DETAILS else (0, 1):
            per = CELLS[lv]
            if lv == 1 and g.GetArea() < LEVEL1_MIN_AREA:
                continue
            s = g.SimplifyPreserveTopology(TOLERANCE[lv])

            def emit(cx, cy, piece, lv=lv, per=per):
                for p in parts(piece, 2):
                    rings = [quantize(p.GetGeometryRef(i).GetPoints(), cx / per, cy / per, per)
                             for i in range(p.GetGeometryCount())]
                    rings = [r[:-1] if r[0] == r[-1] else r for r in rings if len(r) > 3]
                    if rings:
                        areas[lv][cy - lat * per, cx - lon * per].append((kind, rings))
            split(s, per, lon * per, lat * per, (lon + 1) * per, (lat + 1) * per, emit)

    ds = gdal.OpenEx(gpkg, gdal.OF_VECTOR)
    ly = ds.GetLayerByName("areas")
    ly.SetSpatialFilterRect(lon, lat, lon + 1, lat + 1)
    for f in ly:
        add_area(area_kind(f), f.GetGeometryRef())
    if water:
        wds = gdal.OpenEx(water, gdal.OF_VECTOR)
        wl = wds.GetLayer(0)
        wl.SetSpatialFilterRect(lon, lat, lon + 1, lat + 1)
        for f in wl:
            add_area(WATER, f.GetGeometryRef())

    ly = ds.GetLayerByName("lines")
    ly.SetSpatialFilterRect(lon, lat, lon + 1, lat + 1)
    for f in ly:
        kind = ROADS.get(f["highway"]) if f["highway"] else STREAM
        if kind is None or (kind == STREAM and f["tunnel"]):
            continue
        name = label(kind, f["name"], f["ref"]) if MINOR <= kind <= MOTORWAY else b""
        g = f.GetGeometryRef()
        for lv in (2,) if kind in DETAILS else (0, 1):
            if lv == 1 and not (kind >= TERTIARY or (kind == STREAM and f["waterway"] == "river")):
                continue
            per = CELLS[lv]

            def emit(cx, cy, piece, lv=lv, per=per, kind=kind, name=name):
                for p in parts(piece, 1):
                    q = quantize(p.GetPoints(), cx / per, cy / per, per)
                    if len(q) > 1:
                        lines[lv][cy - lat * per, cx - lon * per][kind, name].append(q)
            split(g.Simplify(TOLERANCE[lv]), per, lon * per, lat * per, (lon + 1) * per, (lat + 1) * per, emit)

    tiles = []
    for lv in range(len(CELLS)):
        for cy in range(CELLS[lv]):
            for cx in range(CELLS[lv]):
                a, l = areas[lv].get((cy, cx), []), lines[lv].get((cy, cx), {})
                if not a and not l:
                    tiles.append(b"")
                    continue
                names = sorted({k[1] for k in l if k[1]})
                num = {n: i + 1 for i, n in enumerate(names)}
                b = bytearray()
                varint(b, len(names))
                for n in names:
                    b.append(len(n))
                    b += n
                for kind, rings in sorted(a, key=lambda r: r[0]):       # parks, forest, then water on top
                    b.append(kind)
                    varint(b, len(rings))
                    for r in rings:
                        put_ring(b, r)
                for kind, name in sorted(l):                            # thin roads first, highways last
                    for pts in merge(l[kind, name]):
                        b.append(kind)
                        varint(b, num.get(name, 0))
                        put_ring(b, pts)
                tiles.append(bytes(b))
    if not any(tiles):
        return None
    pos = 16 + 4 * (sum(n * n for n in CELLS) + 1)
    offs = [pos]
    for t in tiles:
        pos += len(t)
        offs.append(pos)
    name = f"{'S' if lat < 0 else 'N'}{abs(lat):02d}{'W' if lon < 0 else 'E'}{abs(lon):03d}.FKM"
    tmp = os.path.join(outdir, name + ".tmp")
    with open(tmp, "wb") as f:
        f.write(struct.pack("<4shhHHI", b"FKM2", lat, lon, CELLS[0], CELLS[1], version))
        f.write(struct.pack(f"<{len(offs)}I", *offs))
        f.writelines(tiles)
    os.replace(tmp, os.path.join(outdir, name))
    return name, pos, max(map(len, tiles)), time.time() - t0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    e = sub.add_parser("extract")
    e.add_argument("out")
    e.add_argument("pbf", nargs="+")
    t = sub.add_parser("tiles")
    t.add_argument("gpkg")
    t.add_argument("water")
    t.add_argument("outdir")
    t.add_argument("--workers", type=int, default=min(os.cpu_count(), 4))
    t.add_argument("--bbox", type=int, nargs=4, metavar=("W", "S", "E", "N"), help="whole degrees; default: all data")
    a = ap.parse_args()
    if a.cmd == "extract":
        return extract(a.out, a.pbf)
    os.makedirs(a.outdir, exist_ok=True)
    if a.bbox:
        w, s, e, n = a.bbox
    else:
        ds = gdal.OpenEx(a.gpkg, gdal.OF_VECTOR)   # keep it: a layer is gone with its data set
        x = ds.GetLayerByName("lines").GetExtent()
        w, e, s, n = math.floor(x[0]), math.ceil(x[1]), math.floor(x[2]), math.ceil(x[3])
    version = int(time.time())
    jobs = [(a.gpkg, a.water, a.outdir, la, lo, version) for la in range(s, n) for lo in range(w, e)]
    total = 0
    with Pool(a.workers) as p:
        for r in p.imap_unordered(square, jobs):
            if r:
                total += r[1]
                print(f"{r[0]}  {r[1] / 1e6:7.2f} MB  largest tile {r[2] / 1024:5.0f} KB  {r[3]:5.0f} s", flush=True)
    print(f"total {total / 1e6:.1f} MB in {a.outdir}")


if __name__ == "__main__":
    sys.exit(main())
