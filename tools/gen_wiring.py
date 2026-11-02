#!/usr/bin/env python3
"""Generate docs/images/wiring.svg. Edit the coordinates/labels below and re-run when the wiring changes."""
import math
import os

FONT = "'Segoe UI','Helvetica Neue',Arial,'DejaVu Sans',sans-serif"
INK = WIRE = "#1f2328"
MUTED = "#57606a"
out = []


def add(s): out.append(s)
def line(x1, y1, x2, y2, w=2): add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{WIRE}" stroke-width="{w}" stroke-linecap="round"/>')
def poly(pts, w=2): add('<polyline points="' + " ".join(f"{x},{y}" for x, y in pts) + f'" fill="none" stroke="{WIRE}" stroke-width="{w}" stroke-linejoin="round" stroke-linecap="round"/>')


def text(x, y, s, size=15, anchor="start", weight="normal", fill=INK):
    add(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" font-weight="{weight}" fill="{fill}" dominant-baseline="middle">{s}</text>')


def gnd(x, y):
    line(x, y, x, y + 10)
    for i, w in enumerate((26, 17, 8)):
        line(x - w / 2, y + 10 + i * 6, x + w / 2, y + 10 + i * 6)


def res_v(x, y1, y2, label):
    add(f'<rect x="{x-11}" y="{y1}" width="22" height="{y2-y1}" fill="#fff" stroke="{WIRE}" stroke-width="2" rx="2"/>')
    text(x + 20, (y1 + y2) / 2, label, 15)


def res_h(x1, x2, y, label):
    add(f'<rect x="{x1}" y="{y-11}" width="{x2-x1}" height="22" fill="#fff" stroke="{WIRE}" stroke-width="2" rx="2"/>')
    text((x1 + x2) / 2, y - 24, label, 15, "middle")


def arrow(x1, y1, x2, y2):
    line(x1, y1, x2, y2, 1.6)
    a = math.atan2(y2 - y1, x2 - x1); L = 8
    p1 = (x2 - L * math.cos(a - 0.45), y2 - L * math.sin(a - 0.45))
    p2 = (x2 - L * math.cos(a + 0.45), y2 - L * math.sin(a + 0.45))
    add(f'<polygon points="{x2},{y2} {p1[0]:.1f},{p1[1]:.1f} {p2[0]:.1f},{p2[1]:.1f}" fill="{WIRE}"/>')


W, H = 900, 700
add(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" font-family="{FONT}">')
add(f'<rect width="{W}" height="{H}" rx="12" fill="#ffffff"/>')   # white background: readable in GitHub dark mode
text(W / 2, 34, "ESP32 AC Remote — Wiring", 22, "middle", "bold")

# ---- ESP32 ----
add('<rect x="40" y="70" width="180" height="550" rx="10" fill="#f1f3f5" stroke="#1f2328" stroke-width="2"/>')
text(130, 100, "ESP32", 20, "middle", "bold"); text(130, 124, "NodeMCU-32S", 14, "middle", fill=MUTED)
for name, y in {"5V": 160, "GPIO 4": 280, "3.3V": 500, "GPIO 27": 545, "GND": 590}.items():
    text(208, y, name, 15, "end", "bold"); line(220, y, 232, y, 2)

# ---- IR transmitter ----
text(470, 104, "IR transmitter", 16, "middle", "bold", fill="#9a3412")
poly([(232, 160), (470, 160), (470, 188)])
res_v(470, 188, 238, "22Ω (47 / 33Ω also OK)")
line(470, 238, 470, 258)
add('<polygon points="451,258 489,258 470,286" fill="#fde2c4" stroke="#1f2328" stroke-width="2" stroke-linejoin="round"/>')
line(451, 286, 489, 286, 2.4)
arrow(494, 264, 520, 246); arrow(494, 278, 520, 260)
text(528, 254, "IR LED 940 nm", 15); text(528, 274, "long lead (+) on top", 13, fill=MUTED)
line(470, 286, 470, 323)
add('<circle cx="452" cy="358" r="34" fill="#fff" stroke="#1f2328" stroke-width="2"/>')
line(438, 338, 438, 378, 3.2)
line(438, 347, 470, 326); line(470, 326, 470, 323)
line(438, 369, 470, 390)
add('<polygon points="470,390 457,389 463,380" fill="#1f2328"/>')
line(470, 390, 470, 422); gnd(470, 422)
text(478, 320, "C", 13, fill=MUTED); text(478, 396, "E", 13, fill=MUTED); text(413, 340, "B", 13, "end", fill=MUTED)
text(500, 358, "PN2222", 16, weight="bold"); text(500, 378, "flat side facing you: E B C", 13, fill=MUTED)
poly([(232, 280), (300, 280), (300, 358), (312, 358)])
res_h(312, 368, 358, "1kΩ"); line(368, 358, 438, 358)

# ---- DHT11 ----
text(710, 456, "Temp / humidity", 16, "middle", "bold", fill="#0b5394")
add('<rect x="640" y="470" width="140" height="140" rx="10" fill="#eaf2fd" stroke="#1f2328" stroke-width="2"/>')
text(740, 545, "DHT11", 18, "middle", "bold")
for name, y in (("VCC", 500), ("DATA", 545), ("GND", 590)):
    text(650, y, name, 13, fill=MUTED); line(628, y, 640, y, 2)
line(232, 500, 628, 500); text(430, 488, "3.3V (NOT 5V)", 13, "middle", fill="#b42318")
line(232, 545, 628, 545)
poly([(628, 590), (600, 590), (600, 602)]); gnd(600, 602)

# ---- ESP32 GND ----
poly([(232, 590), (262, 590), (262, 602)]); gnd(262, 602)

# ---- Notes ----
text(40, 656, "All ground symbols are connected (common ground).", 13, fill=MUTED)
text(40, 678, "The 3-pin DHT11 module has an on-board pull-up; a bare sensor needs 10kΩ between DATA and 3.3V.", 13, fill=MUTED)
add('</svg>')

path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "images", "wiring.svg")
with open(path, "w", encoding="utf-8") as f:
    f.write("\n".join(out))
print("wrote", os.path.normpath(path))
