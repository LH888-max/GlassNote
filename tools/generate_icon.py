#!/usr/bin/env python3
"""Generates the multi-resolution Apple Liquid Glass GlassNote.ico (16..256 px)."""

from __future__ import annotations

import math
import pathlib
from PIL import Image, ImageDraw, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_ICO = ROOT / "assets" / "GlassNote.ico"
OUT_PNG = ROOT / "assets" / "GlassNote_256.png"


def squircle_points(cx: float, cy: float, half_w: float, half_h: float, radius: float, k: float = 4.4, segs: int = 24) -> list[tuple[float, float]]:
    r = min(radius, half_w, half_h)
    exp_inv = 2.0 / k
    pts: list[tuple[float, float]] = []

    def arc(ax: float, ay: float, sx: float, sy: float, rev: bool) -> None:
        for i in range(segs + 1):
            idx = (segs - i) if rev else i
            t = (idx / segs) * (math.pi * 0.5)
            c = max(0.0, math.cos(t)) ** exp_inv
            s = max(0.0, math.sin(t)) ** exp_inv
            pts.append((ax + sx * r * c, ay + sy * r * s))

    arc(cx + half_w - r, cy - half_h + r, 1.0, -1.0, True)
    arc(cx + half_w - r, cy + half_h - r, 1.0, 1.0, False)
    arc(cx - half_w + r, cy + half_h - r, -1.0, 1.0, True)
    arc(cx - half_w + r, cy - half_h + r, -1.0, -1.0, False)
    return pts


def render_master_icon(size: int = 1024) -> Image.Image:
    s = float(size)
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))

    # 1. Soft ambient drop shadow behind the glass squircle tile
    shadow_mask = Image.new("L", (size, size), 0)
    sd = ImageDraw.Draw(shadow_mask)
    sd.polygon(squircle_points(s * 0.5, s * 0.53, s * 0.415, s * 0.415, s * 0.195), fill=115)
    shadow_mask = shadow_mask.filter(ImageFilter.GaussianBlur(radius=s * 0.04))
    shadow_layer = Image.new("RGBA", (size, size), (8, 18, 42, 255))
    shadow_layer.putalpha(shadow_mask)
    img.alpha_composite(shadow_layer)

    # 2. Main G2 Apple Squircle Liquid Glass gradient base (luminous frost azure -> indigo)
    tile_mask = Image.new("L", (size, size), 0)
    td = ImageDraw.Draw(tile_mask)
    tile_pts = squircle_points(s * 0.5, s * 0.5, s * 0.425, s * 0.425, s * 0.195)
    td.polygon(tile_pts, fill=255)

    grad = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    px = grad.load()
    for y in range(size):
        v = y / (s - 1.0)
        for x in range(size):
            u = x / (s - 1.0)
            # Diagonal Apple Liquid Glass cyan -> sky -> royal sapphire luminescence
            t = max(0.0, min(1.0, u * 0.55 + v * 0.65 - 0.10))
            r = int(58 + (30 - 58) * t + (1.0 - v) * 46)
            g = int(196 + (108 - 196) * t + (1.0 - v) * 28)
            b = int(252 + (242 - 252) * t)
            # Soft top-left specular bloom
            dist_tl = math.hypot(u - 0.24, v - 0.20)
            bloom = max(0.0, 1.0 - dist_tl / 0.58) ** 2.2
            r = min(255, int(r + bloom * 95))
            g = min(255, int(g + bloom * 70))
            b = min(255, int(b + bloom * 30))
            px[x, y] = (r, g, b, 255)
    grad.putalpha(tile_mask)
    img.alpha_composite(grad)

    # 3. Inner frosted glass card (floating sticky note layer)
    card_layer = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    cd = ImageDraw.Draw(card_layer)
    card_pts = squircle_points(s * 0.5, s * 0.52, s * 0.285, s * 0.285, s * 0.115)
    cd.polygon(card_pts, fill=(255, 255, 255, 212))
    # Subtle glass card rim
    cd.line(card_pts + [card_pts[0]], fill=(255, 255, 255, 248), width=max(2, int(s * 0.012)), joint="curve")
    img.alpha_composite(card_layer)

    # 4. Crisp checklist checkmark badge + clean glass note lines on the inner sheet
    ui = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ud = ImageDraw.Draw(ui)

    # Row 1: Solid accent blue circular checkbox + white checkmark + primary bar
    c1x, c1y, cr = s * 0.365, s * 0.425, s * 0.056
    ud.ellipse((c1x - cr, c1y - cr, c1x + cr, c1y + cr), fill=(10, 132, 255, 255))
    ck_w = max(3, int(s * 0.022))
    ud.line(
        [
            (c1x - cr * 0.42, c1y + cr * 0.03),
            (c1x - cr * 0.08, c1y + cr * 0.38),
            (c1x + cr * 0.46, c1y - cr * 0.32),
        ],
        fill=(255, 255, 255, 255),
        width=ck_w,
        joint="curve",
    )
    ud.rounded_rectangle(
        (s * 0.455, c1y - s * 0.024, s * 0.695, c1y + s * 0.024),
        radius=s * 0.024,
        fill=(28, 42, 74, 215),
    )

    # Row 2: Unchecked ring + medium bar
    c2y = s * 0.565
    ud.ellipse(
        (c1x - cr, c2y - cr, c1x + cr, c2y + cr),
        fill=(255, 255, 255, 160),
        outline=(10, 132, 255, 220),
        width=max(2, int(s * 0.017)),
    )
    ud.rounded_rectangle(
        (s * 0.455, c2y - s * 0.022, s * 0.665, c2y + s * 0.022),
        radius=s * 0.022,
        fill=(54, 72, 108, 165),
    )

    # Row 3: Subtle short accent bar aligned optically with the text column above
    c3y = s * 0.678
    ud.rounded_rectangle(
        (s * 0.455, c3y - s * 0.018, s * 0.615, c3y + s * 0.018),
        radius=s * 0.018,
        fill=(10, 132, 255, 135),
    )
    img.alpha_composite(ui)

    # 5. Outer hairline + Fresnel specular inner rim on the main tile (crisp contrast on both light & dark themes)
    rim = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    rd = ImageDraw.Draw(rim)
    rd.line(tile_pts + [tile_pts[0]], fill=(14, 48, 108, 95), width=max(2, int(s * 0.012)), joint="curve")
    inner_pts = squircle_points(s * 0.5, s * 0.5, s * 0.412, s * 0.412, s * 0.186)
    rd.line(inner_pts + [inner_pts[0]], fill=(255, 255, 255, 175), width=max(2, int(s * 0.015)), joint="curve")
    img.alpha_composite(rim)

    return img


def render_small_icon(size: int) -> Image.Image:
    """Dedicated simplified high-contrast mipmap for 16px/24px tray & taskbar legibility."""
    big = size * 4
    s = float(big)
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    tile_mask = Image.new("L", (big, big), 0)
    tile_pts = squircle_points(s * 0.5, s * 0.5, s * 0.46, s * 0.46, s * 0.22)
    ImageDraw.Draw(tile_mask).polygon(tile_pts, fill=255)
    grad = Image.new("RGBA", (big, big), (18, 138, 250, 255))
    px = grad.load()
    for y in range(big):
        v = y / (s - 1.0)
        for x in range(big):
            u = x / (s - 1.0)
            t = max(0.0, min(1.0, u * 0.45 + v * 0.65))
            px[x, y] = (int(56 - 24 * t), int(186 - 78 * t), 250, 255)
    grad.putalpha(tile_mask)
    img.alpha_composite(grad)

    d = ImageDraw.Draw(img)
    card_pts = squircle_points(s * 0.5, s * 0.52, s * 0.30, s * 0.30, s * 0.12)
    d.polygon(card_pts, fill=(255, 255, 255, 235))
    # Bold checkmark badge centered on the white note sheet for instant 16px recognition
    d.line(
        [(s * 0.34, s * 0.53), (s * 0.46, s * 0.65), (s * 0.68, s * 0.40)],
        fill=(10, 122, 245, 255),
        width=max(6, int(s * 0.105)),
        joint="curve",
    )
    d.line(tile_pts + [tile_pts[0]], fill=(14, 48, 108, 115), width=max(3, int(s * 0.03)), joint="curve")
    return img.resize((size, size), Image.Resampling.LANCZOS)


def main() -> int:
    OUT_ICO.parent.mkdir(parents=True, exist_ok=True)
    master = render_master_icon(1024)
    small_16 = render_small_icon(16)
    small_24 = render_small_icon(24)
    large_sizes = [(32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    append_imgs = [small_16, small_24] + [master.resize(sz, Image.Resampling.LANCZOS) for sz in large_sizes[:-1]]
    master.resize((256, 256), Image.Resampling.LANCZOS).save(
        OUT_ICO, format="ICO", append_images=append_imgs
    )
    print(f"Generated {OUT_ICO.relative_to(ROOT)} ({OUT_ICO.stat().st_size} B, 7 sizes with custom 16/24px mipmaps)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
