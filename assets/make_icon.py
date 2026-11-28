"""Generate a crisp, multi-resolution Windows .ico (16, 24, 32, 48, 64, 256 px)
matching the split top (5h) / bottom (weekly) arc gauge + white pacing dots."""
import math
import os
import struct
import zlib

def clamp(v, lo=0.0, hi=1.0):
    return lo if v < lo else (hi if v > hi else v)

def smoothstep(edge0, edge1, x):
    t = clamp((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)

def blend(dst, src):
    sr, sg, sb, sa = src
    dr, dg, db, da = dst
    oa = sa + da * (1.0 - sa)
    if oa < 1e-6:
        return (0.0, 0.0, 0.0, 0.0)
    r = (sr * sa + dr * da * (1.0 - sa)) / oa
    g = (sg * sa + dg * da * (1.0 - sa)) / oa
    b = (sb * sa + db * da * (1.0 - sa)) / oa
    return (r, g, b, oa)

def split_arc_alpha(dx, dy, r_mid, half_w, start_deg, sweep_deg, aa):
    """Render an arc from start_deg by sweep_deg (positive CW, negative CCW) with round caps."""
    dist = math.hypot(dx, dy)
    radial = 1.0 - smoothstep(half_w - aa, half_w + aa, abs(dist - r_mid))

    # Angle in degrees [0, 360) with 0 = 3 o'clock, CW positive (matches GDI+)
    ang = math.degrees(math.atan2(dy, dx)) % 360.0
    in_arc = False
    if sweep_deg >= 0:
        rel = (ang - start_deg) % 360.0
        in_arc = rel <= sweep_deg
    else:
        rel = (start_deg - ang) % 360.0
        in_arc = rel <= (-sweep_deg)

    alpha = radial if in_arc else 0.0

    # Round end caps
    a0 = math.radians(start_deg)
    a1 = math.radians(start_deg + sweep_deg)
    d0 = math.hypot(dx - r_mid * math.cos(a0), dy - r_mid * math.sin(a0))
    d1 = math.hypot(dx - r_mid * math.cos(a1), dy - r_mid * math.sin(a1))
    cap = max(1.0 - smoothstep(half_w - aa, half_w + aa, d0),
              1.0 - smoothstep(half_w - aa, half_w + aa, d1))
    return max(alpha, cap)

def render_rgba(size):
    out = bytearray(size * size * 4)
    cx = (size - 1) * 0.5
    cy = (size - 1) * 0.5
    s = size / 64.0
    aa = max(0.75, 0.85 * s)

    bg_r = 29.0 * s
    arc_r = 20.5 * s
    arc_hw = 3.5 * s

    # Top 5h pace white dot at 58%, bottom weekly pace white dot at 34%
    top_dot_ang = math.radians(198.0 + 144.0 * 0.58)
    tdx, tdy = arc_r * math.cos(top_dot_ang), arc_r * math.sin(top_dot_ang)
    bot_dot_ang = math.radians(162.0 - 144.0 * 0.34)
    bdx, bdy = arc_r * math.cos(bot_dot_ang), arc_r * math.sin(bot_dot_ang)

    for y in range(size):
        dy = y - cy
        for x in range(size):
            dx = x - cx
            d = math.hypot(dx, dy)
            col = (0.0, 0.0, 0.0, 0.0)

            # Dark circular badge
            ba = 1.0 - smoothstep(bg_r - aa, bg_r + aa, d)
            if ba > 0.0:
                col = blend(col, (24 / 255.0, 24 / 255.0, 28 / 255.0, ba))
                br_a = 1.0 - smoothstep(0.6 * s, 1.5 * s, abs(d - (bg_r - 0.8 * s)))
                if br_a > 0.0:
                    col = blend(col, (1.0, 1.0, 1.0, br_a * 0.14))

            # Top & bottom tracks
            tt = split_arc_alpha(dx, dy, arc_r, arc_hw, 198.0, 144.0, aa)
            if tt > 0.0:
                col = blend(col, (1.0, 1.0, 1.0, tt * 0.18))
            bt = split_arc_alpha(dx, dy, arc_r, arc_hw, 162.0, -144.0, aa)
            if bt > 0.0:
                col = blend(col, (1.0, 1.0, 1.0, bt * 0.18))

            # Top green arc (5h = 68%) & Bottom green arc (7d = 52%)
            ta = split_arc_alpha(dx, dy, arc_r, arc_hw, 198.0, 144.0 * 0.68, aa)
            if ta > 0.0:
                col = blend(col, (49 / 255.0, 207 / 255.0, 118 / 255.0, ta))
            ba_arc = split_arc_alpha(dx, dy, arc_r, arc_hw, 162.0, -144.0 * 0.52, aa)
            if ba_arc > 0.0:
                col = blend(col, (49 / 255.0, 207 / 255.0, 118 / 255.0, ba_arc))

            # White pacing dots with dark contrast halo
            for px, py in ((tdx, tdy), (bdx, bdy)):
                dp = math.hypot(dx - px, dy - py)
                ha = 1.0 - smoothstep(4.2 * s - aa, 4.2 * s + aa, dp)
                if ha > 0.0:
                    col = blend(col, (18 / 255.0, 18 / 255.0, 20 / 255.0, ha * 0.94))
                wa = 1.0 - smoothstep(2.8 * s - aa, 2.8 * s + aa, dp)
                if wa > 0.0:
                    col = blend(col, (1.0, 1.0, 1.0, wa))

            # Center four-point spark
            star = (abs(dx) ** 0.6 + abs(dy) ** 0.6) ** (1.0 / 0.6)
            sa = 1.0 - smoothstep(7.2 * s - aa, 7.2 * s + aa, star)
            if sa > 0.0:
                col = blend(col, (242 / 255.0, 242 / 255.0, 246 / 255.0, sa))

            idx = (y * size + x) * 4
            out[idx + 0] = int(clamp(col[0]) * 255 + 0.5)
            out[idx + 1] = int(clamp(col[1]) * 255 + 0.5)
            out[idx + 2] = int(clamp(col[2]) * 255 + 0.5)
            out[idx + 3] = int(clamp(col[3]) * 255 + 0.5)
    return bytes(out)

def encode_png(w, h, rgba):
    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)
    raw = bytearray()
    stride = w * 4
    for y in range(h):
        raw.append(0)
        raw.extend(rgba[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
            + chunk(b"IEND", b""))

def write_ico(path, sizes=(16, 24, 32, 48, 64, 256)):
    pngs = [encode_png(sz, sz, render_rgba(sz)) for sz in sizes]
    header = struct.pack("<HHH", 0, 1, len(sizes))
    offset = 6 + 16 * len(sizes)
    entries = bytearray()
    for sz, data in zip(sizes, pngs):
        w = 0 if sz >= 256 else sz
        h = 0 if sz >= 256 else sz
        entries.extend(struct.pack("<BBBBHHII", w, h, 0, 0, 1, 32, len(data), offset))
        offset += len(data)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(header)
        f.write(entries)
        for data in pngs:
            f.write(data)

if __name__ == "__main__":
    out_path = os.path.join(os.path.dirname(__file__), "app.ico")
    write_ico(out_path)
    print(f"Generated {out_path} ({os.path.getsize(out_path)} bytes)")
