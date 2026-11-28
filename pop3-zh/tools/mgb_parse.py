import sys, os, struct, glob, json, argparse
from pathlib import Path
sys.stdout.reconfigure(encoding="utf-8")

ROOT = Path(__file__).resolve().parents[1]
MENU = os.environ.get("POP3_MENU_DIR", r"D:\steam\steamapps\common\Prince of Persia Two Thrones\Menu\ENGLISH")
OUT = str(ROOT / "data/ui/mgb_strings.json")


def clean(s):
    # U+00B3..U+00BE are live key-binding tokens, not ordinary Latin text.
    # Filtering to ASCII silently discarded every tutorial containing a button.
    # Combo pages store entire columns as CRLF-separated text in one field.
    # U+2500..U+257F encode dynamic combo buttons, e.g. U+2534 = attack.
    return all((32 <= ord(c) <= 126) or 0xA0 <= ord(c) <= 0xFF or
               0x2500 <= ord(c) <= 0x257F or c in "\r\n\t" for c in s)


def parse_file(path):
    d = open(path, "rb").read()
    out = []
    i = 0
    while i < len(d) - 8:
        n = struct.unpack_from("<I", d, i)[0]
        if 2 <= n <= 400 and i + 4 + n * 2 <= len(d):
            try:
                s = d[i + 4:i + 4 + n * 2].decode("utf-16le")
            except Exception:
                i += 1
                continue
            if clean(s) and any(c.isalpha() for c in s) and len(s.strip()) >= 2:
                out.append({"offset": i, "len": n, "text": s})
        i += 1
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--source', default=MENU)
    ap.add_argument('--out', default=OUT)
    args = ap.parse_args()
    result = {}
    total = 0
    for p in sorted(glob.glob(os.path.join(args.source, "**", "*.MGB"), recursive=True)):
        name = os.path.relpath(p, args.source)
        strings = parse_file(p)
        seen = set()
        uniq = []
        for s in strings:
            if s["text"] in seen:
                continue
            seen.add(s["text"])
            uniq.append(s)
        result[name] = {"file": name.replace('\\', '/'), "count": len(uniq), "strings": uniq}
        total += len(uniq)
        print(f"{name:24s} {len(uniq):4d}")
    json.dump(result, open(args.out, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print("total:", total, "->", args.out)


if __name__ == "__main__":
    main()
