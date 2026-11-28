import sys, os, struct, math
sys.stdout.reconfigure(encoding="utf-8")
from PIL import Image, ImageDraw, ImageFont

# Serif to match the game's Trajan Pro. Noto Serif SC is a variable font (weight 200-900)
# and is OFL licensed, so it can be shipped with the patch.
FONT_CJK_CANDIDATES = [
    r"C:\Windows\Fonts\NotoSerifSC-VF.ttf",
    r"C:\Windows\Fonts\msyhbd.ttc",
    r"C:\Windows\Fonts\msyh.ttc",
    r"C:\Windows\Fonts\simsun.ttc",
]
FONT_LAT_CANDIDATES = [
    r"C:\Windows\Fonts\NotoSerifSC-VF.ttf",
    r"C:\Windows\Fonts\georgia.ttf",
    r"C:\Windows\Fonts\pala.ttf",
]

MAGIC = b"POP3ZHFONT"
CJK_WEIGHT = int(os.environ.get("ATLAS_CJK_WEIGHT", "450"))
LAT_WEIGHT = int(os.environ.get("ATLAS_LAT_WEIGHT", "500"))


def pick(cands):
    for c in cands:
        if os.path.exists(c):
            return c
    raise SystemExit("no font found")


def make_font(path, size, weight):
    f = ImageFont.truetype(path, size)
    try:
        f.set_variation_by_axes([weight])
    except Exception:
        pass          # static font: weight axis not available, that's fine
    return f


def build(chars, out, base=40):
    cjk_path = pick(FONT_CJK_CANDIDATES)
    lat_path = pick(FONT_LAT_CANDIDATES)
    cjk = make_font(cjk_path, base, CJK_WEIGHT)
    lat = make_font(lat_path, base, LAT_WEIGHT)

    items = []
    for ch in chars:
        cp = ord(ch)
        font = lat if cp < 0x2E80 else cjk
        bbox = font.getbbox(ch, anchor="ls")
        if bbox is None:
            bbox = (0, 0, 0, 0)
        w = max(0, bbox[2] - bbox[0])
        h = max(0, bbox[3] - bbox[1])
        adv = int(round(font.getlength(ch)))
        if adv <= 0:
            adv = base // 2
        items.append({"ch": ch, "cp": cp, "font": font, "bbox": bbox, "w": w, "h": h, "adv": adv})

    cellW = max(i["w"] for i in items) + 2
    cellH = max(i["h"] for i in items) + 2
    cellW = max(cellW, base // 2)
    cellH = max(cellH, base // 2)

    n = len(items)
    cols = max(1, int(math.ceil(math.sqrt(n * cellH / float(cellW)))))
    rows = int(math.ceil(n / float(cols)))
    texW = cols * cellW
    texH = rows * cellH

    def pot(v):
        p = 1
        while p < v:
            p *= 2
        return p

    texW, texH = pot(texW), pot(texH)

    img = Image.new("RGBA", (texW, texH), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    glyphs = []
    for idx, it in enumerate(items):
        cx = (idx % cols) * cellW
        cy = (idx // cols) * cellH
        bx, by = it["bbox"][0], it["bbox"][1]
        draw.text((cx - bx, cy - by), it["ch"], font=it["font"], fill=(255, 255, 255, 255), anchor="ls")
        glyphs.append(struct.pack("<i7hxx", it["cp"], cx, cy, it["w"], it["h"], bx, by, it["adv"]))

    raw = bytearray(img.tobytes("raw", "BGRA"))

    with open(out, "wb") as f:
        f.write(MAGIC)
        f.write(struct.pack("<h", 1))
        f.write(struct.pack("<i", texW))
        f.write(struct.pack("<i", texH))
        f.write(struct.pack("<i", base))
        f.write(struct.pack("<i", int(base * 1.22)))
        f.write(struct.pack("<i", len(glyphs)))
        for g in glyphs:
            f.write(g)
        f.write(bytes(raw))
    print(f"atlas {out}: {texW}x{texH}, {len(glyphs)} glyphs, base={base}px, "
          f"cjk={os.path.basename(cjk_path)}(w{CJK_WEIGHT}) lat={os.path.basename(lat_path)}(w{LAT_WEIGHT})")


if __name__ == "__main__":
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build", "font-atlas.bin")
    base = int(sys.argv[2]) if len(sys.argv) > 2 else 40
    data = sys.stdin.buffer.read().decode("utf-8", "replace") if not sys.stdin.isatty() else ""
    if not data:
        data = "".join(chr(c) for c in range(32, 127))
    chars = []
    seen = set()
    for ch in data:
        if ch in "\r\n\t":
            continue
        if ch not in seen:
            seen.add(ch)
            chars.append(ch)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    build(chars, out, base)
