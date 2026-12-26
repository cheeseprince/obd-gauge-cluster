#!/usr/bin/env python3
"""Draw docs/images/wiring_gps.png: the knob and the optional GPS. Needs matplotlib.

    python3 tools/gps/wiring_diagram.py

Pin names are the ones printed on the CrowPanel next to its ports (board V1.4).
"""
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch

OUT = Path(__file__).resolve().parents[2] / "docs" / "images" / "wiring_gps.png"
BLACK, RED, BLUE, YELLOW, GREY = "#222222", "#d0342c", "#1f6fd0", "#dda000", "#8a8f98"
# gauge side, its GPIO, colour, far side
KNOB = [("GND", "", BLACK, "GND"), ("3V3", "", RED, "3V3"),
        ("SDA", "GPIO 15", BLUE, "SDA"), ("SCL", "GPIO 16", YELLOW, "SCL")]
GPS = [("RX1", "GPIO 18", YELLOW, "TX"), ("TX1", "GPIO 17", GREY, "RX"),
       ("3V3", "", RED, "VCC"), ("GND", "", BLACK, "GND")]
W, H = 1157, 900

fig, ax = plt.subplots(figsize=(W / 100, H / 100), dpi=100)
ax.set_xlim(0, W)
ax.set_ylim(H, 0)
ax.axis("off")


def put(x, y, s, size, color=BLACK, weight="normal", ha="center"):
    ax.text(x, y, s, fontsize=size, color=color, weight=weight, ha=ha, va="center")


def box(x, y, w, h, face):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0,rounding_size=12", fc=face, ec="#333333", lw=2))


def cable(y0, wires, name, note):
    for i, (left, gpio, color, right) in enumerate(wires):
        y = y0 + i * 42
        ax.plot([430, 726], [y, y], color=color, lw=4.5, solid_capstyle="butt")
        for x in (430, 726):
            ax.add_patch(plt.Rectangle((x - 6.5, y - 8.5), 13, 17, color=color))
        put(409, y, left, 13, color, "bold", "right")
        put(746, y, right, 13, color, "bold", "left")
        if gpio:
            put(338, y, gpio, 10.5, "#888888", ha="right")
    put(578, y0 - 52, name, 12.5, "#333333", "bold")
    put(578, y0 - 31, note, 10.5, "#777777")


put(W / 2, 38, "Wiring with the optional GPS: two 4-wire cables", 16.5, weight="bold")
box(65, 85, 376, 730, "#edf1f7")
put(253, 128, 'CrowPanel Advance 3.5"', 16.5, "#111111", "bold")
put(253, 160, "ESP32-S3 · IPS 480×320", 12, "#555555")
box(716, 85, 376, 345, "#ecf6ee")
put(904, 128, "Modulino Knob", 16.5, "#111111", "bold")
put(904, 160, "I²C rotary encoder + push", 12, "#555555")
box(716, 470, 376, 345, "#fdf5e6")
put(904, 513, "Grove GPS (Air530Z)", 16.5, "#111111", "bold")
put(904, 545, "Seeed Studio · optional", 12, "#555555")

put(90, 226, "I²C-OUT port", 12.5, "#333333", "bold", "left")
cable(270, KNOB, "Grove ↔ Qwiic cable", "SparkFun B082MM52ZR")
ax.plot([95, 411], [450, 450], color="#c3cad6", lw=1.2, ls=(0, (4, 4)))
put(90, 611, "UART port", 12.5, "#333333", "bold", "left")
cable(655, GPS, "Standard Grove cable", "no crossover needed")
put(W / 2, 851, "The two ports look alike: check the printed pin names. "
    "Give the GPS antenna a clear view of the sky.", 11, "#555555")
fig.subplots_adjust(0, 0, 1, 1)
fig.savefig(OUT, metadata={"Software": None})
print("wrote", OUT)
