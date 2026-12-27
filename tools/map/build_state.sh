#!/usr/bin/env bash
# Build the gauge's street map for one or more US states.
#
#   tools/map/build_state.sh delaware
#   tools/map/build_state.sh new-jersey new-york       neighbours in one go: see docs/GPS.md
#
# Names are Geofabrik's: https://download.geofabrik.de/north-america/us.html
# Downloads go to ./map-work and are used again next time. The finished files are in
# ./map-work/map: copy that folder to the top of the SD card.
#
# Needs curl, unzip, and GDAL with its Python module (Ubuntu: sudo apt install gdal-bin python3-gdal).
# WORKERS=n sets how many squares are built at once (default 4, about 0.5 GB of RAM each).
set -euo pipefail
[ $# -gt 0 ] || { sed -n '2,13s/^# \{0,1\}//p' "$0"; exit 1; }
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="$PWD/map-work"
mkdir -p "$WORK/map"

# Download to a temporary name, so that an interrupted one is never mistaken for a whole file.
get() { [ -s "$2" ] || { echo "Downloading $1"; curl -fL --progress-bar --retry 3 -o "$2.part" "$1"; mv "$2.part" "$2"; }; }

PBFS=()
for state in "$@"; do
  get "https://download.geofabrik.de/north-america/us/$state-latest.osm.pbf" "$WORK/$state.osm.pbf"
  PBFS+=("$WORK/$state.osm.pbf")
done
# The sea and large bays, for the whole world (about 900 MB).
WATER="$WORK/water-polygons-split-4326/water_polygons.shp"
if [ ! -s "$WATER" ]; then
  get "https://osmdata.openstreetmap.de/download/water-polygons-split-4326.zip" "$WORK/water.zip"
  unzip -oq "$WORK/water.zip" -d "$WORK"
fi

python3 "$HERE/build_map.py" extract "$WORK/extract.gpkg" "${PBFS[@]}"
python3 "$HERE/build_map.py" tiles "$WORK/extract.gpkg" "$WATER" "$WORK/map" --workers "${WORKERS:-4}"
echo
echo "Done. Copy the folder $WORK/map to the top of the SD card (so the card has /map/*.FKM)."
echo "Map data (c) OpenStreetMap contributors, ODbL: say so if you pass the files on."
