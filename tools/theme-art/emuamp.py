#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws the art of the "EmuAmp" theme package (docs/desenho-tecnico-ui-temas.md 8.1c).

Python 3 and Pillow only, no network, no clock, no randomness: the same script writes the same bytes.
Everything is drawn here from flat colors and 1 px bevels; no third-party skin, logo or bitmap is used.

    python3 -I tools/theme-art/emuamp.py [OUT_DIR] [--preview FILE]

OUT_DIR defaults to dist/themes/emuamp/art/. Every 9-slice image is written at 1x and @2x
(`name.png`, `name@2x.png`, the @2x one has every measure doubled and is drawn pixel-exact, not resized),
plus `slices.json`: for each image the four cut distances in 1x pixels in the order top, right, bottom,
left (the order of `Frame::slice` in src/yuzu/theme/manifest.h), the 1x size and what the center holds.
`--preview FILE` also composes a 1280x720 mock of the layout (a review aid, not part of the package).

Layout notes for the package author:
  * title-bar: the gold stripes run across the whole width (they stretch with the middle slice); the title
    label sits on top and must paint its own background in TITLE_BAR_FILL so the stripes stop at the text.
  * panel-frame and lcd-inset, button*, chip-inset: the center is opaque; game-frame: the center is
    transparent (the game surface shows through).
"""

import argparse
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

# --- Colors -----------------------------------------------------------------------------------------
BLACK = "#06070b"             # outermost 1 px outline
PANEL_LIGHT = "#4e546a"       # raised bevel, top and left (cool brushed gunmetal)
PANEL_FILL = "#1e202c"        # panel body (deep indigo-slate)
PANEL_FILL_TOP = "#272a38"    # subtle top sheen
PANEL_FILL_BOT = "#181a24"    # subtle bottom shade
PANEL_SHADOW = "#0e1018"      # raised bevel, bottom and right
GROOVE_DARK = "#0c0d13"       # sunken groove lines
GROOVE_LIGHT = "#3a3f52"
TITLE_BAR_FILL = "#222532"    # title bar body (the title label paints this behind its text)
TITLE_BAR_TOP = "#2f3344"
TITLE_BAR_BOT = "#191b26"
BRASS_LIGHT = "#eed282"       # bright warm gold stripes
BRASS_MID = "#c49b44"
BRASS_DARK = "#5c461a"
LCD_FILL = "#060a0e"          # deep OLED/LCD display
LCD_SCANLINE = "#0a1016"      # subtle CRT/LCD horizontal texture
LCD_EDGE_DARK = "#020305"
LCD_EDGE_LIGHT = "#43485c"
LCD_TEXT = "#6dff90"          # neon mint LCD text
BUTTON_LIGHT = "#f2f4f8"      # bright chrome button top-left highlight
BUTTON_TOP = "#dce0e8"        # brushed silver top
BUTTON_BOT = "#a8aebc"        # brushed silver bottom
BUTTON_SHADOW = "#3b404e"     # chrome button bottom-right bevel
BUTTON_PRESSED_TOP = "#8b919f"
BUTTON_PRESSED_BOT = "#a8aebc"
BUTTON_INK = "#14161c"        # dark charcoal icon/text ink on chrome buttons
CHIP_FILL = "#080b10"
CHIP_EDGE_LIGHT = "#3e4356"
GLYPH_LIGHT = "#d6dae6"
GLYPH_SHADOW = "#08090d"
LED_BEZEL = "#08090d"
# (dark edge, body, bright center) per LED state.
LED_COLORS = {
    "off": ("#101512", "#2a3029", "#3c453b"),
    "orange": ("#5a2d00", "#ff9a1f", "#ffe3a8"),
    "green": ("#0a4a1a", "#2fe05a", "#c9ffd8"),
    "red": ("#5a0808", "#ff3030", "#ffc4c4"),
}

SCALES = (1, 2)
LED_PX = 12
ICON_PX = 14
MAX_PNG_BYTES = 32 * 1024  # per-file ceiling from the task; the theme limit is 4096 px per axis
MAX_AXIS = 4096

# name -> (width, height, slice top/right/bottom/left in 1x px, what the center holds)
SLICED = {
    "panel-frame": (24, 24, (4, 4, 4, 4), "opaque"),
    "title-bar": (24, 22, (4, 6, 4, 6), "opaque"),
    "lcd-inset": (16, 16, (3, 3, 3, 3), "opaque"),
    "button": (20, 20, (4, 4, 4, 4), "opaque"),
    "button-pressed": (20, 20, (4, 4, 4, 4), "opaque"),
    "chip-inset": (12, 12, (3, 3, 3, 3), "opaque"),
    "game-frame": (24, 24, (6, 6, 6, 6), "transparent"),
}
GLYPHS = {"glyph-minimize": (12, 12), "glyph-close": (12, 12)}


def _rgb(hex_color):
    h = hex_color.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def _lerp_color(c0, c1, t):
    r0, g0, b0 = _rgb(c0)
    r1, g1, b1 = _rgb(c1)
    return (int(round(r0 + (r1 - r0) * t)), int(round(g0 + (g1 - g0) * t)),
            int(round(b0 + (b1 - b0) * t)), 255)


def _vgrad(d, s, x0, y0, x1, y1, top_hex, bot_hex):
    """Fills [x0, x1) x [y0, y1) (1x coords) with a vertical gradient."""
    rows = max(1, (y1 - y0) * s)
    for dy in range(rows):
        t = dy / max(1, rows - 1)
        y = y0 * s + dy
        d.line([(x0 * s, y), (x1 * s - 1, y)], fill=_lerp_color(top_hex, bot_hex, t))


def _fill(d, s, x0, y0, x1, y1, color):
    """Fills the 1x pixel box [x0, x1) x [y0, y1) scaled by s."""
    d.rectangle([x0 * s, y0 * s, x1 * s - 1, y1 * s - 1], fill=color)


def _ring(d, s, w, h, layers):
    """Concentric 1 px (1x) bevel rings from the outside in; each layer is (top-left, bottom-right) color."""
    for i, (tl, br) in enumerate(layers):
        # Bottom and right first, then top and left over them, so the two diagonal corners go to br.
        _fill(d, s, i, h - 1 - i, w - i, h - i, br)
        _fill(d, s, w - 1 - i, i, w - i, h - i, br)
        _fill(d, s, i, i, w - 1 - i, i + 1, tl)
        _fill(d, s, i, i, i + 1, h - 1 - i, tl)


def _new(w, h, s):
    img = Image.new("RGBA", (w * s, h * s), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img)


def draw_panel_frame(s):
    w, h, _, _ = SLICED["panel-frame"]
    img, d = _new(w, h, s)
    _vgrad(d, s, 0, 0, w, h, PANEL_FILL_TOP, PANEL_FILL_BOT)
    _ring(d, s, w, h, [(BLACK, BLACK), (PANEL_LIGHT, PANEL_SHADOW), (PANEL_FILL, PANEL_SHADOW),
                       (GROOVE_DARK, GROOVE_LIGHT)])
    return img


def draw_title_bar(s):
    w, h, _, _ = SLICED["title-bar"]
    img, d = _new(w, h, s)
    _vgrad(d, s, 0, 0, w, h, TITLE_BAR_TOP, TITLE_BAR_BOT)
    _ring(d, s, w, h, [(BLACK, BLACK), (PANEL_LIGHT, GROOVE_DARK)])
    # Three warm brass/gold horizontal bars (highlight + mid + shadow), matching classic deck styling.
    for y in (5, 10, 15):
        _fill(d, s, 3, y, w - 3, y + 1, BRASS_LIGHT)
        _fill(d, s, 3, y + 1, w - 3, y + 2, BRASS_DARK)
    return img


def draw_lcd_inset(s):
    w, h, _, _ = SLICED["lcd-inset"]
    img, d = _new(w, h, s)
    d.rectangle([0, 0, w * s - 1, h * s - 1], fill=LCD_FILL)
    for y in range(3, h - 3, 2):
        _fill(d, s, 3, y, w - 3, y + 1, LCD_SCANLINE)
    _ring(d, s, w, h, [(BLACK, BLACK), (LCD_EDGE_DARK, LCD_EDGE_LIGHT), (GROOVE_DARK, GROOVE_DARK)])
    return img


def _button(s, pressed):
    w, h, _, _ = SLICED["button"]
    img, d = _new(w, h, s)
    if pressed:
        _vgrad(d, s, 0, 0, w, h, BUTTON_PRESSED_TOP, BUTTON_PRESSED_BOT)
        _ring(d, s, w, h, [(BLACK, BLACK), (BUTTON_SHADOW, BUTTON_LIGHT), (GROOVE_DARK, BUTTON_BOT),
                           (BUTTON_PRESSED_TOP, BUTTON_PRESSED_BOT)])
    else:
        _vgrad(d, s, 0, 0, w, h, BUTTON_TOP, BUTTON_BOT)
        _ring(d, s, w, h, [(BLACK, BLACK), (BUTTON_LIGHT, BUTTON_SHADOW), (BUTTON_TOP, BUTTON_SHADOW),
                           (BUTTON_TOP, BUTTON_BOT)])
    return img


def draw_button(s):
    return _button(s, False)


def draw_button_pressed(s):
    return _button(s, True)


def draw_chip_inset(s):
    w, h, _, _ = SLICED["chip-inset"]
    img, d = _new(w, h, s)
    d.rectangle([0, 0, w * s - 1, h * s - 1], fill=CHIP_FILL)
    _ring(d, s, w, h, [(BLACK, CHIP_EDGE_LIGHT), (GROOVE_DARK, GROOVE_DARK)])
    return img


def draw_game_frame(s):
    w, h, _, _ = SLICED["game-frame"]
    img, d = _new(w, h, s)  # center stays transparent: only the ring is painted
    _ring(d, s, w, h, [(BLACK, BLACK), (PANEL_LIGHT, PANEL_SHADOW), (PANEL_FILL, PANEL_FILL),
                       (PANEL_FILL_BOT, PANEL_FILL_BOT), (GROOVE_DARK, GROOVE_LIGHT), (BLACK, BLACK)])
    return img


def _glyph(s, shapes):
    w, h = GLYPHS["glyph-minimize"]
    img, d = _new(w, h, s)
    # Shadow first (one 1x px down and right), then the light shape.
    for dx, color in ((1, GLYPH_SHADOW), (0, GLYPH_LIGHT)):
        for x0, y0, x1, y1 in shapes:
            _fill(d, s, x0 + dx, y0 + dx, x1 + dx, y1 + dx, color)
    return img


def draw_glyph_minimize(s):
    return _glyph(s, [(2, 8, 9, 10)])  # the "_"


def draw_glyph_close(s):
    # The "x": two 1x-px diagonals drawn as unit squares so it stays pixel-exact at every scale.
    shapes = []
    for i in range(7):
        shapes.append((2 + i, 2 + i, 3 + i, 3 + i))
        shapes.append((8 - i, 2 + i, 9 - i, 3 + i))
    return _glyph(s, shapes)


def draw_led(state, s):
    """A round 12 px LED; drawn at 16x and reduced with Lanczos (deterministic) for smooth edges."""
    edge, body, glow = LED_COLORS[state]
    k = 16
    size = LED_PX * s
    big = Image.new("RGBA", (size * k, size * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    r = size * k / 2.0
    d.ellipse([0, 0, size * k - 1, size * k - 1], fill=LED_BEZEL)
    d.ellipse([r * 0.16, r * 0.16, size * k - 1 - r * 0.16, size * k - 1 - r * 0.16], fill=edge)
    d.ellipse([r * 0.30, r * 0.30, size * k - 1 - r * 0.30, size * k - 1 - r * 0.30], fill=body)
    # Highlight, up and to the left.
    d.ellipse([r * 0.50, r * 0.42, r * 0.92, r * 0.84], fill=glow)
    return big.resize((size, size), Image.LANCZOS)


def draw_icon(kind, s):
    """Crisp dark hardware-button icon (folder, fullscreen, reset, close, settings)."""
    k = 8
    size = ICON_PX * s
    n = size * k
    big = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    ink = _rgb(BUTTON_INK) + (255,)
    lw = max(1, int(round(n * 0.12)))
    if kind == "load":
        # Folder tab + body outline
        d.rectangle([n * 0.12, n * 0.22, n * 0.48, n * 0.38], fill=ink)
        d.rectangle([n * 0.12, n * 0.32, n * 0.88, n * 0.80], outline=ink, width=lw)
        d.rectangle([n * 0.18, n * 0.42, n * 0.82, n * 0.74], fill=ink)
    elif kind == "fullscreen":
        # Four corner brackets
        p0, p1, arm = n * 0.14, n * 0.86, n * 0.28
        for cx, cy, dx, dy in ((p0, p0, 1, 1), (p1, p0, -1, 1), (p0, p1, 1, -1), (p1, p1, -1, -1)):
            d.line([(cx, cy), (cx + dx * arm, cy)], fill=ink, width=lw)
            d.line([(cx, cy), (cx, cy + dy * arm)], fill=ink, width=lw)
    elif kind == "reset":
        # Circular arrow
        pad = n * 0.18
        d.arc([pad, pad, n - pad, n - pad], start=45, end=330, fill=ink, width=lw)
        # Arrowhead at top-right
        d.polygon([(n * 0.64, n * 0.14), (n * 0.88, n * 0.26), (n * 0.66, n * 0.42)], fill=ink)
    elif kind == "close":
        p0, p1 = n * 0.20, n * 0.80
        d.line([(p0, p0), (p1, p1)], fill=ink, width=lw)
        d.line([(p1, p0), (p0, p1)], fill=ink, width=lw)
    elif kind == "settings":
        # Gear: outer teeth + ring + center hole
        import math
        cx = cy = n / 2.0
        for i in range(8):
            ang = i * math.pi / 4.0
            tx = cx + math.cos(ang) * n * 0.36
            ty = cy + math.sin(ang) * n * 0.36
            tr = n * 0.11
            d.ellipse([tx - tr, ty - tr, tx + tr, ty + tr], fill=ink)
        r_out = n * 0.30
        r_in = n * 0.13
        d.ellipse([cx - r_out, cy - r_out, cx + r_out, cy + r_out], fill=ink)
        d.ellipse([cx - r_in, cy - r_in, cx + r_in, cy + r_in], fill=(0, 0, 0, 0))
    return big.resize((size, size), Image.LANCZOS)


def build():
    """Returns {file name: PIL image} for everything the package ships, and the slices.json content."""
    drawers = {
        "panel-frame": draw_panel_frame, "title-bar": draw_title_bar, "lcd-inset": draw_lcd_inset,
        "button": draw_button, "button-pressed": draw_button_pressed, "chip-inset": draw_chip_inset,
        "game-frame": draw_game_frame,
    }
    images = {}
    slices = {"_meta": {
        "slice-order": "top,right,bottom,left (1x pixels; multiply by 2 for the @2x file)",
        "scales": {"1": "name.png", "2": "name@2x.png"},
        "generator": "tools/theme-art/emuamp.py"}}
    for name, (w, h, sl, center) in SLICED.items():
        t, r, b, l = sl
        assert t + b < h and l + r < w, name
        for s in SCALES:
            images[f"{name}{'' if s == 1 else '@2x'}.png"] = drawers[name](s)
        slices[f"{name}.png"] = {"slice": list(sl), "size": [w, h], "center": center}
    for name, fn in (("glyph-minimize", draw_glyph_minimize), ("glyph-close", draw_glyph_close)):
        for s in SCALES:
            images[f"{name}{'' if s == 1 else '@2x'}.png"] = fn(s)
        slices[f"{name}.png"] = {"slice": [0, 0, 0, 0], "size": list(GLYPHS[name]), "center": "n/a"}
    for state in LED_COLORS:
        for s in SCALES:
            images[f"led-{state}{'' if s == 1 else '@2x'}.png"] = draw_led(state, s)
        slices[f"led-{state}.png"] = {"slice": [0, 0, 0, 0], "size": [LED_PX, LED_PX], "center": "n/a"}
    for kind in ("load", "fullscreen", "reset", "close", "settings"):
        for s in SCALES:
            images[f"icon-{kind}{'' if s == 1 else '@2x'}.png"] = draw_icon(kind, s)
        slices[f"icon-{kind}.png"] = {"slice": [0, 0, 0, 0], "size": [ICON_PX, ICON_PX], "center": "n/a"}
    images["space.png"] = Image.new("RGBA", (1, 1), (0, 0, 0, 0))
    return images, slices


def write_all(out_dir):
    images, slices = build()
    os.makedirs(out_dir, exist_ok=True)
    for name, img in images.items():
        if max(img.size) > MAX_AXIS:
            raise SystemExit(f"{name}: {img.size} exceeds {MAX_AXIS} px per axis")
        path = os.path.join(out_dir, name)
        # No pnginfo, no timestamps: the bytes depend only on the pixels.
        img.save(path, format="PNG", optimize=True)
        if os.path.getsize(path) >= MAX_PNG_BYTES:
            raise SystemExit(f"{name}: {os.path.getsize(path)} bytes, ceiling is {MAX_PNG_BYTES}")
    with open(os.path.join(out_dir, "slices.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(slices, f, indent=2, sort_keys=False)
        f.write("\n")
    return images, slices


# --- Preview (review aid) -----------------------------------------------------------------------------
def _nine(dst, img, slice_, box):
    """Pastes a 9-slice image (1x) into box = (x, y, w, h): corners as is, edges and center stretched."""
    t, r, b, l = slice_
    x, y, w, h = box
    iw, ih = img.size
    xs = [(0, l, x, l), (l, iw - r, x + l, w - l - r), (iw - r, iw, x + w - r, r)]
    ys = [(0, t, y, t), (t, ih - b, y + t, h - t - b), (ih - b, ih, y + h - b, b)]
    for sy0, sy1, dy, dh in ys:
        for sx0, sx1, dx, dw in xs:
            if dw <= 0 or dh <= 0 or sx1 <= sx0 or sy1 <= sy0:
                continue
            piece = img.crop((sx0, sy0, sx1, sy1)).resize((dw, dh), Image.NEAREST)
            dst.alpha_composite(piece, (dx, dy))


def preview(images, slices, font_dir, path):
    W, H = 1280, 720
    canvas = Image.new("RGBA", (W, H), "#2a2c31")
    d = ImageDraw.Draw(canvas)
    vt = lambda n: ImageFont.truetype(os.path.join(font_dir, "VT323-Regular.ttf"), n)
    dseg = lambda n: ImageFont.truetype(os.path.join(font_dir, "DSEG7Classic-Regular.ttf"), n)

    def nine(name, box):
        _nine(canvas, images[f"{name}.png"], slices[f"{name}.png"]["slice"], box)

    def title(x, y, w, text):
        nine("title-bar", (x, y, w, 16))
        f = vt(16)
        tw = d.textlength(text, font=f)
        cx = x + w / 2
        d.rectangle([cx - tw / 2 - 6, y + 2, cx + tw / 2 + 5, y + 13], fill=TITLE_BAR_FILL)
        d.text((cx - tw / 2, y - 1), text, font=f, fill=BRASS_LIGHT)
        canvas.alpha_composite(images["glyph-minimize.png"], (x + w - 28, y + 2))
        canvas.alpha_composite(images["glyph-close.png"], (x + w - 15, y + 2))

    def button(x, y, w, h, text, pressed=False):
        nine("button-pressed" if pressed else "button", (x, y, w, h))
        f = vt(16)
        tw = d.textlength(text, font=f)
        off = 1 if pressed else 0
        d.text((x + (w - tw) / 2 + off, y + (h - 14) / 2 - 2 + off), text, font=f, fill=GLYPH_LIGHT)

    # Top strip (about four status bars tall): controls, performance monitor, a small clock panel.
    strip_h = 96
    nine("panel-frame", (6, 6, W - 12, strip_h))
    title(12, 12, 400, "EMUAMP")
    nine("lcd-inset", (12, 30, 400, 40))
    d.text((18, 33), "FIRE EMBLEM WEAVE", font=vt(20), fill=LCD_TEXT)
    d.text((300, 33), "00:12:48", font=dseg(20), fill=LCD_TEXT)
    for i, label in enumerate(("LOAD", "FULL", "RESET", "CLOSE")):
        button(12 + i * 101, 74, 97, 22, label, pressed=(label == "RESET"))
    title(424, 12, 580, "PERFORMANCE")
    nine("lcd-inset", (424, 30, 580, 66))
    for i in range(0, 560, 4):  # a placeholder frame-time graph
        hgt = 10 + (i * 7) % 23
        d.rectangle([432 + i, 92 - hgt, 434 + i, 92], fill="#2fb84a")
    d.text((880, 33), "60", font=dseg(26), fill=LCD_TEXT)
    d.text((930, 38), "FPS", font=vt(20), fill=LCD_TEXT)
    d.text((880, 66), "16.6 MS", font=vt(18), fill=LCD_TEXT)
    title(1016, 12, 258, "CLOCK")
    nine("lcd-inset", (1016, 30, 258, 66))
    d.text((1040, 44), "21:47", font=dseg(34), fill=LCD_TEXT)

    # The framed game area (grey placeholder behind the transparent center).
    gy, gh = strip_h + 12, H - strip_h - 12 - 34
    d.rectangle([6, gy, W - 7, gy + gh - 1], fill="#5a5a5a")
    d.text((W / 2 - 40, gy + gh / 2 - 12), "GAME", font=vt(32), fill="#8a8a8a")
    nine("game-frame", (6, gy, W - 12, gh))

    # Bottom bar: buttons, chips and the shader LED.
    by = H - 30
    nine("panel-frame", (0, by - 4, W, 34))
    button(8, by, 90, 22, "SETTINGS")
    x = 110
    for text, led in (("INPUT: PRO CONTROLLER", "green"), ("BATTERY ||||", None), ("VRAM 5.2/16 GB", None),
                      ("FPS 60", None), ("SHADERS: COMPILING 3", "orange")):
        f = vt(18)
        tw = int(d.textlength(text, font=f)) + (22 if led else 0) + 16
        nine("chip-inset", (x, by, tw, 22))
        tx = x + 8
        if led:
            canvas.alpha_composite(images[f"led-{led}.png"], (x + 6, by + 5))
            tx += 18
        d.text((tx, by + 1), text, font=f, fill=LCD_TEXT)
        x += tw + 6
    canvas.alpha_composite(images["led-off.png"], (W - 140, by + 5))
    canvas.alpha_composite(images["led-red.png"], (W - 122, by + 5))
    d.text((W - 100, by), "21:47", font=dseg(16), fill=LCD_TEXT)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    canvas.convert("RGB").save(path, format="PNG")


def main(argv):
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.normpath(os.path.join(here, "..", ".."))
    package = os.path.join(root, "dist", "themes", "emuamp")
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument("out_dir", nargs="?", default=os.path.join(package, "art"))
    ap.add_argument("--preview", metavar="FILE", help="also compose a 1280x720 layout mock")
    args = ap.parse_args(argv)
    images, slices = write_all(args.out_dir)
    print(f"wrote {len(images)} PNGs and slices.json to {args.out_dir}")
    if args.preview:
        preview(images, slices, os.path.join(package, "fonts"), args.preview)
        print(f"preview: {args.preview}")


if __name__ == "__main__":
    main(sys.argv[1:])
