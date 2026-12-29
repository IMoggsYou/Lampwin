# SPDX-License-Identifier: GPL-3.0-or-later
# MacWin - Copyright (C) 2026 IMoggsYou. Created by IMoggsYou: https://github.com/IMoggsYou/Lampwin

"""Publish the gallery from one verified, local Build snapshot directory.

    python tools/media/compose.py build/snapshots
    python tools/media/compose.py build/snapshots --out build/gallery

Requires Python 3.10+, Pillow, Windows' Segoe UI fonts and FFmpeg.
There is no running host or access to a personal profile.
"""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
FONTS = Path(os.environ.get("WINDIR", r"C:\Windows")) / "Fonts"
LANCZOS = Image.Resampling.LANCZOS


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def backdrop(width, height, palette="night"):
    """Build the same flowing bands for the header, gallery and social card."""
    palettes = {
        "night": ["101631", "22255c", "46349d", "8751dd", "e893fb", "ffb58d", "653fe9", "2536af", "121e59"],
        "day": ["cdedff", "aedbff", "99b5ff", "b3afff", "ffd6ed", "ffe3ca", "ecafed", "999afa", "7699f9"],
        "dusk": ["0d1832", "141f46", "232577", "354dd6", "5fbcff", "8febfa", "564ee2", "3e2e8c", "191b49"],
    }
    colors = [tuple(bytes.fromhex(c)) for c in palettes[palette]]
    stops = [0, .24, .45, .57, .645, .68, .74, .82, 1]
    # The field is continuous. Typography and the app renders use the original resolution.
    w, h = 620, 340
    canvas = Image.new("RGB", (w, h))
    pixels = canvas.load()
    for x in range(w):
        u = x / (w - 1)
        bend = math.cos(5.5 * (u - .17)) * .088 + .07 * math.sin(9 * u)
        for y in range(h):
            v = y / (h - 1)
            t = max(0, min(1, .34*u + .61*v + .06 - bend + .048*math.sin(5.2*u - 4.1*v)))
            k = next(i for i in range(8) if t <= stops[i+1])
            f = (t-stops[k]) / (stops[k+1]-stops[k])
            f = f*f*(3-2*f)
            rgb = [a*(1-f) + b*f for a, b in zip(colors[k], colors[k+1])]
            for band, curve in enumerate([.70, .83, 1.03]):
                d = v - (curve + .14*math.cos(5*u + .56*band) - .55*u + .05*math.sin(10*u))
                if d > 0:
                    tint = colors[(6, 7, 8)[band]]
                    alpha = .77 - .35 * math.exp(-7*d)
                    rgb = [a*(1-alpha)+b*alpha for a, b in zip(rgb, tint)]
                shine = math.exp(-abs(d)*95) * (8 if palette == "day" else 22)
                rgb = [v + shine for v in rgb]
            pixels[x,y] = tuple(min(255, round(v)) for v in rgb)
    return canvas.resize((width, height), LANCZOS).convert("RGBA")


def place(canvas, image, x, y, width, radius=18):
    window = image.convert("RGBA")
    if window.width != width:
        window = window.resize((width, round(window.height * width / window.width)), LANCZOS)
    shade = Image.new("L", canvas.size)
    shade.paste(window.getchannel("A"), (x, y + radius // 2))
    shade = shade.filter(ImageFilter.GaussianBlur(radius)).point(lambda a: round(a * .38))
    canvas.paste((8, 8, 32, 255), mask=shade)
    canvas.alpha_composite(window, (x, y))


def cover(icon, front, back, width, height):
    canvas = backdrop(width, height)
    unit = width / 1600
    pos = lambda p: round(p * unit)
    middle = height // 2
    # Leave space around the title even at the narrower link-preview aspect ratio.
    place(canvas, back, pos(818), middle-pos(281), pos(715), pos(28))
    place(canvas, front, pos(665), middle-pos(216), pos(712), pos(32))
    place(canvas, icon, pos(103), middle-pos(184), pos(148), pos(12))
    draw = ImageDraw.Draw(canvas)
    title = ImageFont.truetype(str(FONTS / "segoeuib.ttf"), pos(114))
    small = ImageFont.truetype(str(FONTS / "seguisb.ttf"), pos(34))
    draw.text((pos(98), middle-pos(13)), "Lampwin", font=title, fill="white", anchor="lt")
    draw.text((pos(108), middle+pos(146)), "Windows 11   ·   x64", font=small, fill="#ecf1ff", anchor="lt")
    return canvas


def render(folder, out):
    out.mkdir(parents=True, exist_ok=True)
    inputs, outputs = {}, {}
    manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8-sig"))
    hashes = {e["path"].replace("\\", "/"): e["sha256"].lower() for e in manifest}
    if len(hashes) != len(manifest):
        raise ValueError("Duplicate snapshot paths")

    def get_path(path):
        source = folder / path
        if not source.resolve().is_relative_to(folder.resolve()) or digest(source) != hashes[path]:
            raise ValueError(f"Unverified snapshot {path}")
        inputs[path] = hashes[path]
        return source

    def page(name, section, bottom=False):
        index = json.loads((folder / name / "pages.json").read_text(encoding="utf-8-sig"))
        fn = index[section]
        if bottom:
            fn = fn.removesuffix(".png") + "-end.png"
        # The WPF render target includes opaque desktop pixels outside the window.
        image = Image.open(get_path(f"{name}/{fn}")).convert("RGBA")
        mask = Image.new("L", (image.width*2, image.height*2))
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, mask.width-1, mask.height-1), radius=30, fill=255)
        image.putalpha(mask.resize(image.size, LANCZOS))
        return image

    def save(name, image, rounded=True):
        if rounded:
            mask = Image.new("L", (image.width*2, image.height*2))
            ImageDraw.Draw(mask).rounded_rectangle((0, 0, mask.width-1, mask.height-1), radius=48, fill=255)
            image.putalpha(mask.resize(image.size, LANCZOS))
        image.save(out / name, optimize=True)
        outputs[name] = digest(out / name)

    icon = Image.open(ROOT / "assets/MacWin.ico").convert("RGBA")
    save("icon.png", icon, False)
    light = page("settings-en", "animations")
    dark = page("en-dark", "corners")
    save("lampwin.png", cover(icon, light, dark, 1600, 678))
    save("social-preview.png", cover(icon, light, dark, 1280, 640).convert("RGB"), False)
    for name, window, palette in (
        ("settings-light.png", light, "day"),
        ("settings-dark.png", dark, "dusk"),
        ("app-icons.png", page("en-dark", "icons", True), "night"),
        ("privacy.png", page("settings-en", "privacy"), "day"),
        ("desktop.png", page("en-dark", "desktop"), "dusk"),
        ("island-settings.png", page("settings-en", "island"), "day"),
    ):
        canvas = backdrop(1016, 772, palette)
        place(canvas, window, 68, 61, 880)
        save(name, canvas)

    # Keep whole rows of the sample sheets. Abort on a layout change instead of
    # silently publishing an image cut through the middle of a control.
    widgets = Image.open(get_path("widgets-light/widgets.png")).convert("RGBA")
    island = Image.open(get_path("island/island.png")).convert("RGBA")
    if widgets.size != (1740, 2820) or island.size != (1230, 1311):
        raise ValueError("Review the widget and island gallery layout")
    save("widgets.png", widgets.crop((0, 0, 1740, 1140)))
    save("island.png", island.crop((0, 0, 1230, 814)))
    canvas = backdrop(1536, 1092, "dusk")
    for n, lang in enumerate(("ja", "ar", "hi", "pl")):
        place(canvas, page(lang, "animations"), 52 + n % 2 * 732, 32 + n // 2 * 528, 700)
    save("languages.png", canvas)

    for i in range(207):
        get_path(f"modern/frame{i:04d}.png")
    if len(list((folder / "modern").glob("frame*.png"))) != 207:
        raise ValueError("Unexpected genie frame count")
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-framerate", "30",
                    "-i", str(folder / "modern/frame%04d.png"), "-vf",
                    "scale=960:420:flags=lanczos,split[a][b];[a]palettegen=max_colors=224[p];"
                    "[b][p]paletteuse=dither=sierra2_4a:diff_mode=rectangle", "-loop", "0", str(out / "demo.gif")],
                   check=True)
    outputs["demo.gif"] = digest(out / "demo.gif")
    record = {"version": (ROOT / "VERSION").read_text().strip(),
              "icon": digest(ROOT / "assets/MacWin.ico"), "inputs": inputs, "outputs": outputs}
    (out / "gallery.json").write_text(json.dumps(record, sort_keys=True, indent=2) + "\n", encoding="utf-8",
                                      newline="\n")
    print(f"Generated {len(outputs)} assets from {len(inputs)} verified snapshots.")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("snapshots", type=Path)
    cli.add_argument("--out", type=Path, default=ROOT / "docs/media")
    args = cli.parse_args()
    render(args.snapshots, args.out)
