# Wiring

Almost everything is on-board or plug-in. The **only wiring you must assemble is a single
I²C cable** from the display panel to the rotary knob. **The knob is optional:** without it the gauge
uses its touchscreen, and there is nothing to wire. A GPS is optional too: see
[Optional: GPS](#optional-gps).

![Wiring: one I²C cable, panel to knob](images/wiring.png)

## The one connection: panel → knob

| CrowPanel I²C-OUT (Grove plug) | Wire | Modulino Knob (Qwiic plug) |
| :--- | :---: | :--- |
| GND | ⚫ black | GND |
| 3.3 V | 🔴 red | 3.3 V |
| SDA — GPIO 15 | 🔵 blue | SDA |
| SCL — GPIO 16 | 🟡 yellow | SCL |

**The two ends use different connectors** — a **Grove** plug (4-pin, 2.0 mm pitch) on the
CrowPanel's I²C-OUT port, and a **Qwiic** plug (JST-SH, 1.0 mm pitch) on the knob. Bridge
them with the **SparkFun Qwiic-to-Grove cable** (`B082MM52ZR`). That specific cable is
straight-through; many generic Grove↔Qwiic cables are *crossed* and would put 3.3 V on a
data line, so use this one.

It is plug-and-play — no soldering, no resistors. The Modulino's push button and encoder
both ride the same I²C bus; no extra wires.

> **I²C bus note:** the knob shares the GPIO 15/16 bus with the on-board RTC (0x51) and the
> capacitive touch controller (0x14 on the V1.4 board). The Modulino answers at a different address (0x3A),
> so there is no conflict. The touch controller is only read when no knob is found.
> This bus is not thread-safe in firmware — all I²C access runs on
> the input task.

## Optional: GPS

With a GPS the gauge sets its own clock, time zone and sunrise/sunset times. Without one,
nothing changes. See [`GPS.md`](GPS.md) for what it does and what it stores.

![Wiring with the optional GPS: knob on the I²C-OUT port, GPS on the UART port](images/wiring_gps.png)

| Printed on the CrowPanel | Grove GPS (Air530Z) |
| :--- | :--- |
| `IO18-RX1` | TX |
| `IO17-TX1` | RX |
| `3V3` | VCC |
| `GND` | GND |

A standard Grove cable makes these connections. Use the port with those labels, not the I²C port
the knob is on. **Tested with one receiver only:** the Seeed Studio
[Grove GPS (Air530Z)](https://wiki.seeedstudio.com/Grove-GPS-Air530/) with its own antenna, on a
CrowPanel Advance 3.5" V1.4. Give the antenna a clear view of the sky.

## Everything else — no wiring

| Part | How it connects |
| :--- | :--- |
| Display + backlight | On-board SPI (SCLK 42 / MOSI 39 / DC 41 / CS 40 / RST 2 / BL 38) |
| microSD | On-board, dedicated HSPI bus (SCK 5 / MISO 4 / MOSI 6 / CS 7) |
| RTC + coin cell | On-board (PCF8563 @ 0x51 on the I²C bus above) |
| OBD adapter | Plugs into the vehicle's OBD-II port; links over Bluetooth (BLE on this board) |
| Power | Truck USB (switched 5 V) → board USB-C |

## Mounting the knob

The knob is cable-connected, so it can mount anywhere the Grove-Qwiic cable reaches — the
same face as the screen, or off to one side within reach. The 3D-printed case
([Printables](https://www.printables.com/model/1788789-odb-gauge-cluster-case)) positions
it beside the display.
