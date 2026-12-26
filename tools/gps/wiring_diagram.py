#!/usr/bin/env python3
"""Draw docs/images/wiring_gps.png. Needs matplotlib.

    python3 tools/gps/wiring_diagram.py

Pin names are the ones printed on the CrowPanel next to the port (board V1.4, J15).
"""
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch

OUT = Path(__file__).resolve().parents[2] / "docs" / "images" / "wiring_gps.png"
WIRES = [  # gauge side, its GPIO, colour, GPS side
    ("RX1", "GPIO 18", "#dda000", "TX"),
    ("TX1", "GPIO 17", "#8a8f98", "RX"),
    ("3V3", "", "#d0342c", "VCC"),
    ("GND", "", "#222222", "GND"),
]

fig, ax = plt.subplots(figsize=(11.57, 6.8), dpi=100)
ax.set_xlim(0, 1157)
ax.set_ylim(680, 0)
ax.axis("off")


def put(x, y, s, size, color="#222222", weight="normal", ha="center"):
    ax.text(x, y, s, fontsize=size, color=color, weight=weight, ha=ha, va="center")


put(578, 38, "Optional GPS: one 4-wire Grove cable", 16.5, weight="bold")
put(252, 97, "UART port  ·  Grove socket", 12.5, "#333333", "bold")
put(252, 122, "(printed: IO18-RX1, IO17-TX1, 3V3, GND)", 10.5, "#777777")
put(903, 97, "Grove socket", 12.5, "#333333", "bold")
put(903, 122, "(plus its own antenna)", 10.5, "#777777")
for x, face in ((65, "#edf1f7"), (716, "#ecf6ee")):
    ax.add_patch(FancyBboxPatch((x, 160), 376, 401, boxstyle="round,pad=0,rounding_size=12", fc=face, ec="#333333", lw=2))
put(253, 212, 'CrowPanel Advance 3.5"', 16.5, "#111111", "bold")
put(253, 252, "ESP32-S3 · IPS 480×320", 12, "#555555")
put(904, 212, "Grove GPS (Air530Z)", 16.5, "#111111", "bold")
put(904, 252, "Seeed Studio · 9600 baud", 12, "#555555")
for i, (left, gpio, color, right) in enumerate(WIRES):
    y = 320 + i * 51
    ax.plot([430, 726], [y, y], color=color, lw=4.5, solid_capstyle="butt")
    for x in (430, 726):
        ax.add_patch(plt.Rectangle((x - 6.5, y - 8.5), 13, 17, color=color))
    put(409, y, left, 13, color, "bold", "right")
    put(746, y, right, 13, color, "bold", "left")
    if gpio:
        put(334, y, gpio, 10.5, "#888888", ha="right")
put(578, 516, "Standard Grove cable", 12.5, "#333333", "bold")
put(578, 538, "no crossover needed", 10.5, "#777777")
put(578, 607, "Not the I²C port used by the knob.  Give the antenna a clear view of the sky.", 11, "#555555")
fig.subplots_adjust(0, 0, 1, 1)
fig.savefig(OUT, metadata={"Software": None})
print("wrote", OUT)
