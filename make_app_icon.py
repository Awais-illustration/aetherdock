#!/usr/bin/env python3
"""Generate the custom AetherDock 256x256 application icon."""
import math
from pathlib import Path
from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parent / "packaging" / "aetherdock.png"
SIZE = 512  # render at 2x and downsample for ultra-crisp edges


def main():
    OUT.parent.mkdir(parents=True, exist_ok=True)
    img = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    px = img.load()

    # Sleek deep sapphire-to-indigo squircle with glowing cyan top-left aurora
    for y in range(SIZE):
        ty = y / (SIZE - 1)
        for x in range(SIZE):
            tx = x / (SIZE - 1)
            cx = (tx - 0.5) * 2.0 / 0.90
            cy = (ty - 0.5) * 2.0 / 0.90
            d = (abs(cx) ** 4.4 + abs(cy) ** 4.4) ** (1.0 / 4.4)
            if d > 1.0:
                continue
            alpha = 255 if d < 0.985 else int(255 * (1.0 - (d - 0.985) / 0.015))

            # Radial aurora glow
            g1 = math.exp(-((tx - 0.28) ** 2 + (ty - 0.24) ** 2) / 0.16)
            g2 = math.exp(-((tx - 0.78) ** 2 + (ty - 0.76) ** 2) / 0.22)
            r = 16 + 24 * ty + 52 * g1 + 96 * g2
            g = 24 + 54 * (1.0 - ty) + 165 * g1 + 68 * g2
            b = 58 + 75 * (1.0 - ty * 0.5) + 185 * g1 + 170 * g2

            # Subtle glass border glint
            rim = max(0.0, 1.0 - abs(d - 0.95) / 0.05) ** 2 * 95
            px[x, y] = (
                min(255, int(r + rim)),
                min(255, int(g + rim)),
                min(255, int(b + rim)),
                max(0, min(255, alpha)),
            )

    # Stylized liquid-glass "A" arch floating above the dock pill
    arch = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    ad = ImageDraw.Draw(arch)
    pts = []
    for i in range(60):
        t = i / 59.0
        px_x = 132 + t * 248
        px_y = 290 - math.sin(t * math.pi) ** 1.15 * 175
        pts.append((px_x, px_y))
    ad.line(pts, fill=(210, 245, 255, 235), width=26, joint="curve")
    ad.line(pts, fill=(255, 255, 255, 255), width=9, joint="curve")
    img = Image.alpha_composite(img, arch)

    # Frosted crystalline dock pill
    pill = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    pd = ImageDraw.Draw(pill)
    pd.rounded_rectangle(
        (68, 308, SIZE - 68, 408),
        radius=50,
        fill=(235, 246, 255, 118),
        outline=(255, 255, 255, 240),
        width=6,
    )
    # 3 crisp luminous dock orb dots inside the pill
    for ox, col in [
        (162, (112, 214, 255, 245)),
        (256, (255, 255, 255, 250)),
        (350, (186, 152, 255, 245)),
    ]:
        pd.ellipse((ox - 24, 334, ox + 24, 382), fill=col, outline=(255, 255, 255, 235), width=3)
    img = Image.alpha_composite(img, pill)

    # Delicate floating ice-bubble sparkle dots
    sd = ImageDraw.Draw(img)
    for bx, by, br in [(140, 128, 12), (382, 148, 16), (344, 98, 9)]:
        sd.ellipse((bx - br, by - br, bx + br, by + br), fill=(225, 248, 255, 200), outline=(255, 255, 255, 245), width=2)

    img = img.resize((256, 256), Image.Resampling.LANCZOS)
    img.save(OUT, "PNG")
    print(f"Wrote app icon: {OUT}")


if __name__ == "__main__":
    main()
