"""Build the Katana UI artwork and the .dgtex files that replace the stock
Machete inventory icon and weapon-card textures through vise-textures.asi.

Outputs:
  assets/katana/ui/katana_icon.png                 512x256 RGBA inventory/wheel icon
  assets/katana/ui/katana_card.png                 512x256 RGB weapon card
  mods/textures/vi_katana_wheel_icon.dgtex        replaces weaponspec_melee_machete_default
  mods/textures/vi_katana_wheel_card.dgtex        replaces GRID_SML_L_WPN_melee_machete

Both targets live in data/ttdb/ui/ttdb_ui.ttpf. The icon is BC7_UNORM (mode 0,
64 KiB tiles) and the card BC1_UNORM (mode 2, 4 KiB tiles). The stock pool is
read only for its directory record/descriptor; no game file is written.

Run with VISE_ROOT pointing at a VISE 0.9.1 source checkout (for
scripts/stream-texture) and the game folder as --game (default C:\\Vidya\\game):
    set VISE_ROOT=C:\\Vidya\\vise_mods\\_work\\vise-091
    python -I tools\\build_katana_ui.py
"""
from __future__ import annotations

import argparse
import math
import os
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFilter

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
ASSETS = ROOT / "assets" / "katana" / "ui"
TEXTURES = ROOT / "mods" / "textures"

ICON_TEXTURE_NAME = "weaponspec_melee_machete_default"
CARD_TEXTURE_NAME = "GRID_SML_L_WPN_melee_machete"
POOL_REL = "data\\ttdb\\ui\\ttdb_ui.ttpf"


def _vise_dir(explicit: str | None) -> pathlib.Path:
    raw = explicit or os.environ.get("VISE_ROOT") or str((ROOT / ".." / "VISE").resolve())
    return pathlib.Path(raw).resolve()


def _import_vise(vise: pathlib.Path):
    for rel in ("scripts/stream-texture", "scripts/stream-prop"):
        p = str(vise / rel)
        if p not in sys.path:
            sys.path.insert(0, p)
    import dgtex  # noqa: E402
    import ttpf  # noqa: E402
    return dgtex, ttpf


# ---- vector artwork -------------------------------------------------------------------------------

def _quad(p0, p1, p2, steps=24):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        u = 1.0 - t
        pts.append((u * u * p0[0] + 2 * u * t * p1[0] + t * t * p2[0],
                    u * u * p0[1] + 2 * u * t * p1[1] + t * t * p2[1]))
    return pts


def _rounded_rect(draw, box, radius, fill, outline=None, width=1):
    draw.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)


def _draw_katana_layer(scale: int = 4, card: bool = False, resize: bool = True) -> Image.Image:
    """Katana pointing right, handle on the left, on a 512x256 logical canvas."""
    w, h = 512 * scale, 256 * scale
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))

    def s(v):
        return v * scale

    def pts(pairs):
        return [(s(x), s(y)) for x, y in pairs]

    # Blade polygon in logical coordinates: gentle upward curve toward the tip.
    top = _quad((188, 126), (330, 118), (450, 96), 36)
    lower = _quad((188, 145), (330, 138), (450, 103), 36)
    blade = top + [(463, 91)] + list(reversed(lower))

    # Outline first (slightly expanded by drawing stroked polygon).
    blade_mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(blade_mask).polygon(pts(blade), fill=255)

    # Steel gradient: bright upper half, cool grey lower edge, diagonal highlight.
    import numpy as np
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    yn = yy / max(1, h - 1)
    base = 244.0 - 70.0 * np.clip((yn - 0.36) / 0.26, 0.0, 1.0)
    band = np.exp(-(((xx + yy * 1.7) / s(48.0)) - 6.4) ** 2) * 16.0
    r = np.clip(base - 4.0 + band, 0, 255)
    g = np.clip(base + 1.0 + band, 0, 255)
    b = np.clip(base + 9.0 + band, 0, 255)
    steel = Image.fromarray(np.stack([r, g, b, np.full_like(r, 255)], axis=-1).astype("uint8"), "RGBA")
    img.paste(steel, (0, 0), blade_mask)

    d = ImageDraw.Draw(img)
    outline = (72, 76, 86, 235)
    # Blade edge lines: spine and cutting edge.
    d.line(pts(blade + [blade[0]]), fill=outline, width=max(1, int(s(1.25))), joint="curve")
    # Bright hamon-like highlight just above the cutting edge.
    edge_hi = [(x, y - 2.0) for x, y in lower[2:]]
    d.line(pts(edge_hi), fill=(255, 255, 255, 150), width=max(1, int(s(0.9))), joint="curve")

    # Habaki collar (gold/steel) at the blade base.
    d.polygon(pts([(180, 124), (196, 124), (195, 145), (180, 145)]),
              fill=(206, 188, 150, 255), outline=outline)
    d.line(pts([(182, 127), (193, 127)]), fill=(255, 250, 235, 180), width=max(1, int(s(0.8))))

    # Tsuba guard: rounded gold oval.
    d.ellipse([s(160), s(110), s(181), s(161)], fill=(177, 138, 58, 255), outline=(74, 57, 25, 245),
              width=max(1, int(s(1.5))))
    d.ellipse([s(164), s(115), s(177), s(156)], fill=(217, 178, 88, 255))
    d.arc([s(164), s(115), s(177), s(156)], 110, 250, fill=(255, 235, 170, 150),
          width=max(1, int(s(1.0))))

    # Handle: dark wrapped grip with gold diamond wrap and metal pommel.
    grip = [s(76), s(127), s(162), s(125), s(164), s(146), s(78), s(148)]
    d.polygon(pts([(76, 127), (162, 125), (164, 146), (78, 148)]),
              fill=(30, 31, 37, 255), outline=outline)
    grip_mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(grip_mask).polygon(pts([(76, 127), (162, 125), (164, 146), (78, 148)]), fill=255)
    wrap = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    wd = ImageDraw.Draw(wrap)
    for i in range(-2, 9):
        cx = 83 + i * 13
        for dx, col in ((0, (196, 160, 86, 210)),):
            wd.line(pts([(cx - 7, 126), (cx + 6, 150)]), fill=col, width=max(1, int(s(1.1))))
            wd.line(pts([(cx + 7, 124), (cx - 6, 150)]), fill=(86, 72, 42, 220), width=max(1, int(s(0.9))))
    img.paste(wrap, (0, 0), Image.composite(wrap.getchannel("A"), Image.new("L", (w, h), 0), grip_mask))
    d.polygon(pts([(76, 127), (162, 125), (164, 146), (78, 148)]), outline=outline)
    # Pommel cap.
    _rounded_rect(d, [s(66), s(126), s(79), s(149)], s(3), (181, 143, 62, 255),
                  outline=(74, 57, 25, 245), width=max(1, int(s(1.4))))
    # Small menuki accents on the grip.
    for cx in (102, 135):
        d.ellipse([s(cx - 3), s(134), s(cx + 3), s(140)], fill=(214, 177, 92, 220), outline=(70, 55, 28, 180))

    # Card version: warm specular glint along the blade and a darker grip.
    if card:
        glint = _quad((232, 130), (310, 121), (404, 103), 26)
        d.line(pts(glint), fill=(255, 255, 255, 85), width=max(1, int(s(2.0))), joint="curve")

    # Soft dark outer edge for the icon.
    if not resize:
        return img
    return img.resize((512, 256), Image.LANCZOS)


def make_icon() -> Image.Image:
    icon = _draw_katana_layer(4, card=False)
    # Keep the icon centered horizontally like the stock Machete icon.
    bbox = icon.getchannel("A").getbbox()
    if bbox:
        shifted = Image.new("RGBA", icon.size, (0, 0, 0, 0))
        cx = (bbox[0] + bbox[2]) / 2.0
        dx = int(round(256.0 - cx))
        shifted.paste(icon, (dx, 0))
        icon = shifted
    return icon


def make_card() -> Image.Image:
    # Lavender painted-wall background similar to the stock weapon cards.
    import numpy as np
    rng = np.random.default_rng(7)
    W, H = 2048, 1024
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t = yy / max(1, H - 1)
    r = 231.0 - 18.0 * t
    g = 213.0 - 20.0 * t
    b = 231.0 - 17.0 * t
    # Low-frequency wall unevenness + subtle grain.
    low = rng.normal(0.0, 1.0, (32, 64)).astype(np.float32)
    low_img = Image.fromarray(np.clip(low * 22 + 128, 0, 255).astype("uint8"), "L").resize((W, H), Image.BICUBIC)
    uneven = (np.asarray(low_img, dtype=np.float32) - 128.0) * 0.16
    grain = rng.normal(0.0, 1.3, (H, W)).astype(np.float32)
    shade = uneven + grain
    bg = np.stack([np.clip(r + shade, 0, 255), np.clip(g + shade, 0, 255),
                   np.clip(b + shade * 0.9, 0, 255), np.full_like(r, 255)], axis=-1).astype("uint8")
    canvas = Image.fromarray(bg, "RGBA")

    # Soft cast shadow under the blade.
    shadow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    sd.ellipse([300, 550, 1720, 780], fill=(66, 54, 84, 95))
    shadow = shadow.filter(ImageFilter.GaussianBlur(42))
    canvas.alpha_composite(shadow)

    blade = _draw_katana_layer(4, card=True, resize=False)
    # Nudge the card art slightly up so its shadow sits under the blade.
    art = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    art.alpha_composite(blade, (0, -48))
    canvas.alpha_composite(art)
    out = canvas.convert("RGB").resize((512, 256), Image.LANCZOS)
    return out


# ---- exact Gfx10 level-0 tiling (VISE ttp decoder blockPattern) -----------------------------------

def _block_pattern(elem: int, tile_mode: int) -> str:
    if elem == 8:
        return "xyxxyyxyxyxyx" if tile_mode == 0 else "xyyxxyxyx"
    return "xyxyyxyxyxyx" if tile_mode == 0 else "yyxxyxyx"


def _pattern_map(pat: str, tl: int):
    xs = sum(1 for c in pat[:tl] if c == "x")
    ys = tl - xs
    tw, th = 1 << xs, 1 << ys
    pairs = []
    for j in range(1 << tl):
        x = y = xi = yi = 0
        for b in range(tl):
            bit = (j >> b) & 1
            if pat[b] == "x":
                x |= bit << xi
                xi += 1
            else:
                y |= bit << yi
                yi += 1
        pairs.append((x, y))
    return tw, th, pairs


def tile_level0(blocks: bytes, bw: int, bh: int, elem: int, tile_mode: int) -> bytes:
    """Tile linear row-major blocks exactly like the game's Gfx10 level-0 layout."""
    total = bw * bh
    if len(blocks) != total * elem:
        raise ValueError("block payload size does not match dimensions")
    pat = _block_pattern(elem, tile_mode)
    bits = max(0, total.bit_length() - 1)
    tl = min(len(pat), bits)
    tw, th, pairs = _pattern_map(pat, tl)
    if total != (1 << bits):
        raise ValueError("level-0 block count is not a power of two")
    tpr = max((bw + tw - 1) // tw, 1)
    jmap = {(x, y): j for j, (x, y) in enumerate(pairs)}
    out = bytearray(total * elem)
    for by in range(bh):
        for bx in range(bw):
            key = (bx % tw, by % th)
            if key not in jmap:
                raise ValueError("block lies outside the tile pattern")
            k = (by // th) * tpr + (bx // tw)
            idx = (k << tl) | jmap[key]
            if idx >= total:
                raise ValueError("tiled block index out of range")
            src = (by * bw + bx) * elem
            out[idx * elem:(idx + 1) * elem] = blocks[src:src + elem]
    return bytes(out)


def detile_level0(tiled: bytes, bw: int, bh: int, elem: int, tile_mode: int) -> bytes:
    """Inverse used by the self-check (mirrors VISE ttp.cpp detile())."""
    total = bw * bh
    if len(tiled) != total * elem:
        raise ValueError("tiled payload size does not match dimensions")
    pat = _block_pattern(elem, tile_mode)
    bits = max(0, total.bit_length() - 1)
    tl = min(len(pat), bits)
    tw, th, pairs = _pattern_map(pat, tl)
    tpr = max((bw + tw - 1) // tw, 1)
    mask = (1 << tl) - 1
    out = bytearray(total * elem)
    for i in range(total):
        k = i >> tl
        x = (k % tpr) * tw + pairs[i & mask][0]
        y = (k // tpr) * th + pairs[i & mask][1]
        if x >= bw or y >= bh:
            raise ValueError("tile maps outside the block grid")
        src = i * elem
        dst = (y * bw + x) * elem
        out[dst:dst + elem] = tiled[src:src + elem]
    return bytes(out)


def _encode_blocks(image: Image.Image, fmt: int, ttpf):
    import numpy as np
    if fmt == 98:
        level = image.convert("RGBA")
        if level.getchannel("A").getextrema()[0] < 255:
            level = ttpf._bleed_rgb(level)
        blocks = ttpf._bc7_mode6_blocks(ttpf._blocks_of(level))
        return blocks, blocks.shape[1], blocks.shape[0], 16
    if fmt == 71:
        if "A" in image.getbands() and image.getchannel("A").getextrema()[0] < 255:
            raise ValueError("BC1 target needs an opaque image")
        data = ttpf._compress_bc(image.convert("RGB"), "BC1")
        bw, bh = (image.width + 3) // 4, (image.height + 3) // 4
        if len(data) != bw * bh * 8:
            raise ValueError("Unexpected BC1 payload size")
        return np.asarray(bytearray(data), dtype=np.uint8).reshape(bh, bw, 8), bw, bh, 8
    raise ValueError(f"unsupported UI target format {fmt}")


def build_dgtex(pool_path: pathlib.Path, texture_name: str, png_path: pathlib.Path,
                out_path: pathlib.Path, dgtex, ttpf, pool: dict) -> None:
    key = dgtex.mm3_64(texture_name)
    if key not in pool["index_of"]:
        raise SystemExit(f"texture '{texture_name}' (0x{key:016X}) is not in {pool_path}")
    idx = pool["index_of"][key]
    record = pool["records"][idx]
    info = ttpf.descriptor_fields(record)
    if (info["width"], info["height"], info["mips"], info["dimension"], info["depth"]) != (512, 256, 1, 1, 1):
        raise SystemExit(f"unexpected target descriptor for {texture_name}: {info}")
    fmt = info["format"]
    tile_mode = info["mode"] >> 1
    tile_bytes = 65536 if tile_mode == 0 else 4096
    if ttpf.tile_for_mode(info["mode"]) != tile_bytes:
        raise SystemExit(f"unexpected tile mode for {texture_name}: mode {info['mode']}")

    image = Image.open(png_path)
    bw, bh = (info["width"] + 3) // 4, (info["height"] + 3) // 4
    import numpy as np
    blocks, real_bw, real_bh, elem = _encode_blocks(image, fmt, ttpf)
    if (real_bw, real_bh) != (bw, bh):
        raise SystemExit(f"{png_path}: wrong dimensions for {texture_name}")
    linear = blocks.tobytes()
    tiled = tile_level0(linear, bw, bh, elem, tile_mode)
    if detile_level0(tiled, bw, bh, elem, tile_mode) != linear:
        raise SystemExit(f"{texture_name}: tiling self-check failed")
    pieces = ttpf.template_pieces(pool, record, len(tiled)) or [len(tiled)]
    align = tile_bytes
    dgtex.write_dgtex(out_path, action=dgtex.REPLACE, key=key, record=record, align=align,
                      pool_rel=POOL_REL, data=tiled, pieces=pieces)
    print(f"{out_path}: replaces '{texture_name}' key 0x{key:016X} {tex_name(fmt)} "
          f"mode {info['mode']} ({tile_mode}, {tile_bytes // 1024} KiB tiles), {len(tiled)} bytes")


def tex_name(fmt: int) -> str:
    return {71: "BC1_UNORM", 98: "BC7_UNORM"}.get(fmt, f"format {fmt}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--vise", default=None, help="VISE source checkout with scripts/stream-texture")
    ap.add_argument("--game", default=os.environ.get("VISE_GAME_DIR", r"C:\Vidya\game"),
                    help="game folder containing data\\ttdb\\ui\\ttdb_ui.ttpf")
    ap.add_argument("--no-png", action="store_true", help="reuse the PNGs under assets/katana/ui")
    a = ap.parse_args()

    dgtex, ttpf = _import_vise(_vise_dir(a.vise))
    ASSETS.mkdir(parents=True, exist_ok=True)
    TEXTURES.mkdir(parents=True, exist_ok=True)
    icon_png = ASSETS / "katana_icon.png"
    card_png = ASSETS / "katana_card.png"
    if not a.no_png:
        make_icon().save(icon_png)
        make_card().save(card_png)
        print(f"wrote {icon_png} and {card_png}")
    for p in (icon_png, card_png):
        if not p.is_file():
            raise SystemExit(f"missing UI artwork: {p} (run without --no-png)")

    pool_path = pathlib.Path(a.game) / "data" / "ttdb" / "ui" / "ttdb_ui.ttpf"
    if not pool_path.is_file():
        raise SystemExit(f"game UI pool not found: {pool_path}")
    pool = ttpf.read_pool_directory(pool_path)
    build_dgtex(pool_path, ICON_TEXTURE_NAME, icon_png, TEXTURES / "vi_katana_wheel_icon.dgtex", dgtex, ttpf, pool)
    build_dgtex(pool_path, CARD_TEXTURE_NAME, card_png, TEXTURES / "vi_katana_wheel_card.dgtex", dgtex, ttpf, pool)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
