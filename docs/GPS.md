# Optional GPS

A GPS receiver lets the gauge look after its own clock, and can point to nearby license plate
cameras. It is optional: with none fitted, the gauge behaves exactly as before.

## What it does

| | |
| :--- | :--- |
| **Clock** | Set at the first fix, then checked every 15 minutes |
| **Time zone and daylight saving** | From your position. Arizona and Hawaii are handled |
| **Automatic night mode** | Sunrise and sunset for where you are |
| **Cameras page** | Arrows to known license plate cameras. See [below](#cameras-page) |
| **Street map** | Behind the arrows, if you put one on the SD card. See [below](#street-map-optional) |
| **GPS status page** | Menu → **GPS status**: fix, satellites, signal bars, antenna |

Time zones cover the United States and its borders. Elsewhere the gauge keeps the last zone it
knew, or the one you typed in.

![The GPS status page](images/gps_status.png)

The page stays open until you press the knob or tap the screen. Engine alarms still appear over it.

## Cameras page

Arrows from your vehicle to known license plate readers (Flock and other brands), with the
distance to each. The nearest one is red. "x2" means two cameras in nearly the same direction.

![The Cameras page](images/cameras.png)

| | |
| :--- | :--- |
| **Open it** | Turn the knob past the last gauge, or swipe past the last page. Or Menu → **Cameras** |
| **Range** | Menu → **Camera range**: 0.1, 0.25, 0.5 or 1 mile |
| **Get the list** | Menu → **Update cameras**. Set up WiFi first (Menu → **WiFi setup**) |

The page and its menu rows appear once a GPS has been detected. Until you have driven faster than
3 mph for a few seconds the page shows **NORTH UP**; after that, up is the front of your vehicle.

- **The firmware contains no camera list.** The gauge downloads it from
  [FlockHopper](https://dontgetflocked.com/data), about 4 MB, only when you ask for it. OBD
  readings stop during the update, and the gauge restarts afterwards. Do it while parked.
- When the list is over 30 days old, the gauge offers an update at start-up, at most once a day.
- If the download fails or looks wrong, the old list stays in use.
- **The list is not complete.** Volunteers map these cameras. One may be missing, moved or gone.
- It is only a display. It does not sound or flash a warning, and engine alarms cover it.
- The list covers the United States.

Follow the law where you drive, and do not operate the gauge while driving.

## Street map (optional)

With map files on the SD card, the Cameras page shows streets behind the arrows. Each camera is a
dot where it really is. A see-through wedge shows which way it faces, where that is known. The
wedge does **not** show how far the camera sees.

![The Cameras page over a street map, with invented streets](images/cameras_map.png)

The map turns with your vehicle and zooms by itself, so that the nearest camera stays in view.
Without map files, or outside the area they cover, you get the plain arrows.

We do not host map files. You build them for your state from
[OpenStreetMap](https://www.openstreetmap.org/copyright), on a computer with Linux:

```bash
sudo apt install gdal-bin python3-gdal curl unzip
tools/map/build_state.sh delaware
```

State names are the ones [Geofabrik](https://download.geofabrik.de/north-america/us.html) uses,
such as `new-jersey`. Then:

1. Format the card as **FAT32**, if it is not already.
2. Copy the folder `map-work/map` to the top of the card, so that it holds `/map/*.FKM`.
3. Put the card in the gauge and restart it.

| | Delaware | Delaware and Rhode Island |
| :--- | :--- | :--- |
| Download from Geofabrik | 22 MB | 75 MB |
| Time to build, after the downloads | 24 seconds | 2 min 40 s |
| Memory | 0.4 GB | 1 GB |
| Size on the card | 7 MB | 24 MB |

Measured on a desktop computer with the default four workers. The first run also downloads the sea
and large bays for the whole world, about 900 MB.

- **Near a state line, build both states in one command:** `build_state.sh new-jersey new-york`.
  One file covers one degree of latitude and longitude. Building the states one after the other
  would replace the shared files, and leave one side empty.
- To update the map, delete the `.osm.pbf` files in `map-work` and build again.
- The gauge shows the map as it was on the day you built it. **It does not give directions.**
- The SD card log keeps working. Both use the same card.


## What it stores

- **One location**, so that night mode works before the next fix. It is replaced when you have
  moved about 25 miles or changed time zone. There is no history.
- Positions are **not** written to the SD card log or the serial console.
- Your position is never sent anywhere. **Update cameras** downloads the whole national list, so
  the request does not say where you are.

To use a typed-in location instead, enter it in **WiFi setup**, or switch **Location** in the menu
to MANUAL. A GPS then only sets the clock.

## Hardware

| Part | Tested |
| :--- | :--- |
| Receiver | Seeed Studio [**Grove GPS (Air530Z)**](https://wiki.seeedstudio.com/Grove-GPS-Air530/), GPS and BeiDou |
| Antenna | The one supplied with it |
| Cable | Standard 4-wire Grove cable |
| Display | CrowPanel Advance 3.5", board V1.4 |

![Wiring: knob on the I²C-OUT port, GPS on the UART port](images/wiring_gps.png)

On the test drive it found its position 106 seconds after power-on, using 10
satellites. Other receivers that send NMEA at 9600 baud may work, but have not been tried. Wiring
details: [`WIRING.md`](WIRING.md#optional-gps).

## If there is no fix

- **NO GPS** in the menu: nothing is arriving. Check the cable and the port.
- **NO FIX**: allow a minute or two outdoors after the gauge has been off for some hours. The
  receiver has to download orbit data from each satellite, about 30 seconds of clean signal each.
- **Antenna: NOT CONNECTED** on the status page: check the antenna plug.

## Data credit

Street map: © OpenStreetMap contributors, [ODbL](https://opendatacommons.org/licenses/odbl/). The credit
is also on the map. If you pass map files on to others, say where they come from.
`src/gps/map_store.h` documents the format.

Camera locations: DeFlock volunteers and OpenStreetMap contributors
([ODbL](https://opendatacommons.org/licenses/odbl/)), via FlockHopper
([dontgetflocked.com](https://dontgetflocked.com)). `tools/gps/pack_cameras.py` documents the format
the gauge converts the list to.

Time zone boundaries: [timezone-boundary-builder](https://github.com/evansiroky/timezone-boundary-builder)
2026f, © OpenStreetMap contributors, [ODbL](https://opendatacommons.org/licenses/odbl/). The packed
file `data/tz.bin` is under the same licence. To rebuild it:

```bash
# timezones-now.geojson.zip from the 2026f release contains combined-now.json
python3 tools/gps/pack_tz.py combined-now.json data/tz.bin
```
