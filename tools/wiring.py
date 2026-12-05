"""Draw the RX wiring: nRF52840 SuperMini -> GY-PCM5102. Output: docs/wiring.png"""
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Rectangle

plt.rcParams["font.family"] = ["Segoe UI", "DejaVu Sans", "sans-serif"]

LEFT = ["006", "008", "GND", "GND", "017", "020", "022", "024", "100", "011", "104", "106"]
RIGHT = ["RAW", "GND", "RST", "VCC", "031", "029", "002", "115", "113", "111", "010", "009"]
PCM = ["SCK", "BCK", "DIN", "LCK", "GND", "VIN"]
USED_L = {3: "GND", 4: "017", 5: "020", 6: "022"}
USED_R = {3: "VCC"}

fig, ax = plt.subplots(figsize=(7, 10), dpi=150)
ax.set_xlim(0, 10)
ax.set_ylim(0, 15)
ax.axis("off")

# SuperMini, chip side up, USB at the top
bx0, bx1, by0, by1 = 3.0, 7.0, 6.4, 14.0
ax.add_patch(FancyBboxPatch((bx0, by0), bx1 - bx0, by1 - by0,
                            boxstyle="round,pad=0.05", fc="#222", ec="#000"))
ax.add_patch(Rectangle((4.3, 13.6), 1.4, 0.9, fc="#bbb", ec="#555"))
ax.text(5, 14.05, "USB-C", ha="center", va="center", fontsize=8)
ax.text(5, 6.1, "SuperMini (chip side up)", ha="center", va="top", color="black", fontsize=9)

pitch, ytop = 0.6, 13.2
pin = {}
for i, (l, r) in enumerate(zip(LEFT, RIGHT)):
    y = ytop - i * pitch
    for name, x, ha, tx, used in ((l, bx0 + 0.3, "left", bx0 + 0.6, i in USED_L),
                                  (r, bx1 - 0.3, "right", bx1 - 0.6, i in USED_R)):
        ax.add_patch(plt.Circle((x, y), 0.17, fc="#d4a017", ec="#7a5a00", zorder=3))
        ax.text(tx, y, name, ha=ha, va="center", fontsize=10 if used else 9,
                fontweight="bold" if used else "normal", color="#ffd54a" if used else "#888")
    pin[("L", i)] = (bx0 + 0.3, y)
    pin[("R", i)] = (bx1 - 0.3, y)

# GY-PCM5102 below
px0, px1, py0, py1 = 2.0, 8.0, 0.8, 3.6
ax.add_patch(FancyBboxPatch((px0, py0), px1 - px0, py1 - py0,
                            boxstyle="round,pad=0.05", fc="#6a2c91", ec="#3d1956"))
ax.text(4.6, 1.3, "GY-PCM5102", ha="center", va="center", color="white", fontsize=10)
ax.add_patch(Rectangle((7.1, 1.0), 0.7, 0.9, fc="#111"))
ax.text(7.45, 2.05, "Phones", ha="center", va="bottom", color="white", fontsize=8)
pcm = {}
for j, name in enumerate(PCM):
    x, y = 2.75 + j * 0.9, 3.2
    ax.add_patch(plt.Circle((x, y), 0.17, fc="#d4a017", ec="#7a5a00", zorder=3))
    ax.text(x, 2.75, name, ha="center", va="center", color="white", fontsize=10, fontweight="bold")
    pcm[name] = (x, y)

# SCK-GND jumper on the PCM board (under the labels)
(sx, sy), (gx, gy) = pcm["SCK"], pcm["GND"]
ax.plot([sx, sx, gx, gx], [2.5, 2.15, 2.15, 2.5], color="white", lw=2.0, ls=(0, (2, 1.5)))
ax.text((sx + gx) / 2, 2.05, "tie SCK to GND", ha="center", va="top", color="white", fontsize=8)


def wire(a, b, color, xm, ymid):
    (x0, y0), (x1, y1) = a, b
    ax.plot([x0, xm, xm, x1, x1], [y0, y0, ymid, ymid, y1], color=color, lw=2.6,
            solid_capstyle="round", solid_joinstyle="round", zorder=2)


wire(pin[("L", 3)], pcm["GND"], "#000000", 0.8, 4.0)
wire(pin[("L", 4)], pcm["BCK"], "#1f77b4", 1.2, 5.2)
wire(pin[("L", 5)], pcm["LCK"], "#2ca02c", 1.6, 4.4)
wire(pin[("L", 6)], pcm["DIN"], "#ff7f0e", 2.0, 4.8)
wire(pin[("R", 3)], pcm["VIN"], "#d62728", 8.8, 4.0)

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "wiring.png")
os.makedirs(os.path.dirname(out), exist_ok=True)
fig.savefig(out, bbox_inches="tight", facecolor="white")
print(os.path.abspath(out))
