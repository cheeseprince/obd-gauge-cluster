# Optional GPS

A GPS receiver lets the gauge look after its own clock. It is optional: with none fitted, the
gauge behaves exactly as before.

## What it does

| | |
| :--- | :--- |
| **Clock** | Set at the first fix, then checked every 15 minutes |
| **Time zone and daylight saving** | From your position. Arizona and Hawaii are handled |
| **Automatic night mode** | Sunrise and sunset for where you are |
| **GPS status page** | Menu → **GPS status**: fix, satellites, signal bars, antenna |

Time zones cover the United States and its borders. Elsewhere the gauge keeps the last zone it
knew, or the one you typed in.

## What it stores

- **One location**, so that night mode works before the next fix. It is replaced when you have
  moved about 25 miles or changed time zone. There is no history.
- Positions are **not** written to the SD card log or the serial console.
- Nothing is sent anywhere.

To use a typed-in location instead, enter it in **WiFi setup**, or switch **Location** in the menu
to MANUAL. A GPS then only sets the clock.

## Hardware

Tested with the Seeed Studio **Grove GPS (Air530Z)**. Wiring: [`WIRING.md`](WIRING.md#optional-gps).
Other receivers that send NMEA at 9600 baud may work, but have not been tried.

## If there is no fix

- **NO GPS** in the menu: nothing is arriving. Check the cable and the port.
- **NO FIX**: allow a minute or two outdoors after the gauge has been off for some hours. The
  receiver has to download orbit data from each satellite, about 30 seconds of clean signal each.
- **Antenna: NOT CONNECTED** on the status page: check the antenna plug.

## Data credit

Time zone boundaries: [timezone-boundary-builder](https://github.com/evansiroky/timezone-boundary-builder)
2026f, © OpenStreetMap contributors, [ODbL](https://opendatacommons.org/licenses/odbl/). The packed
file `data/tz.bin` is under the same licence. To rebuild it:

```bash
# timezones-now.geojson.zip from the 2026f release contains combined-now.json
python3 tools/gps/pack_tz.py combined-now.json data/tz.bin
```
