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

![The GPS status page](images/gps_status.png)

The page stays open until you press the knob. Engine alarms still appear over it.

## What it stores

- **One location**, so that night mode works before the next fix. It is replaced when you have
  moved about 25 miles or changed time zone. There is no history.
- Positions are **not** written to the SD card log or the serial console.
- Nothing is sent anywhere.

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

Time zone boundaries: [timezone-boundary-builder](https://github.com/evansiroky/timezone-boundary-builder)
2026f, © OpenStreetMap contributors, [ODbL](https://opendatacommons.org/licenses/odbl/). The packed
file `data/tz.bin` is under the same licence. To rebuild it:

```bash
# timezones-now.geojson.zip from the 2026f release contains combined-now.json
python3 tools/gps/pack_tz.py combined-now.json data/tz.bin
```
