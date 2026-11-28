import sys, os, re, struct
from pathlib import Path
sys.stdout.reconfigure(encoding="utf-8")

ROOT = str(Path(__file__).resolve().parents[1])
SUBS = os.path.join(ROOT, "build", "subtitles.txt")
ATLAS = os.path.join(ROOT, "build", "font-atlas.bin")

MIN_DUR = 0.7
MAX_ZH_LINE = 22
MAX_EN_LINE = 44
MOVIE_W = 800          # 影片缓冲区宽度（实测 800x600）
ZH_PX = 24
EN_PX = 16


def parse(path):
    tracks = []
    cur = None
    for lineno, line in enumerate(open(path, encoding="utf-8-sig"), 1):
        line = line.rstrip("\r\n")
        if not line or line.startswith("#"):
            continue
        if line.startswith("track "):
            cur = {"name": line[6:].strip(), "cues": [], "line": lineno}
            tracks.append(cur)
        elif line.startswith("cue ") and cur is not None:
            parts = line[4:].split(maxsplit=2)
            cur["cues"].append({"start": float(parts[0]), "end": float(parts[1]),
                                "speaker": parts[2] if len(parts) == 3 else '',
                                "zh": [], "en": [], "line": lineno})
        elif line.startswith("zh ") and cur and cur["cues"]:
            cur["cues"][-1]["zh"].append(line[3:])
        elif line.startswith("en ") and cur and cur["cues"]:
            cur["cues"][-1]["en"].append(line[3:])
    return tracks


def atlas_chars():
    d = open(ATLAS, "rb").read()
    assert d[:10] == b"POP3ZHFONT"
    p = 10 + 2 + 16
    n = struct.unpack_from("<i", d, p)[0]
    p += 4
    base = struct.unpack_from('<i', d, 20)[0]
    chars = {}
    for _ in range(n):
        cp = struct.unpack_from("<i", d, p)[0]
        chars[chr(cp)] = struct.unpack_from('<h', d, p + 16)[0] / base
        p += 20
    return chars


def main():
    tracks = parse(SUBS)
    have = atlas_chars()
    problems = []
    total = 0
    for t in tracks:
        prev_end = -1.0
        for c in t["cues"]:
            total += 1
            where = f'{t["name"]} @{c["start"]:.2f}'
            if c["end"] <= c["start"]:
                problems.append(f'{where}: end <= start')
            if not t['name'].startswith('VOICE_') and c["end"] - c["start"] < MIN_DUR:
                problems.append(f'{where}: 时长 {c["end"]-c["start"]:.2f}s < {MIN_DUR}s')
            if c["start"] < prev_end - 0.01:
                problems.append(f'{where}: 与前一条重叠 (prev end {prev_end:.2f})')
            prev_end = c["end"]
            if not c["zh"]:
                problems.append(f'{where}: 没有中文行')
            if not c["en"]:
                problems.append(f'{where}: 没有英文行')
            if not c['speaker'].strip():
                problems.append(f'{where}: 没有说话者')
            label = c['speaker'] + '：'
            for ch in label:
                if ch not in have:
                    problems.append(f'{where}: 说话者字形缺失 {ch!r}')
            if c['zh']:
                width = sum(have.get(ch, 1) for ch in label + c['zh'][0]) * ZH_PX
                if width > MOVIE_W * .9:
                    problems.append(f'{where}: 姓名及中文首行 {width:.0f}px 超过安全宽度')
            for l in c["zh"]:
                if len(l) > MAX_ZH_LINE:
                    problems.append(f'{where}: 中文行 {len(l)} 字 > {MAX_ZH_LINE}')
                if len(l) * ZH_PX > MOVIE_W:
                    problems.append(f'{where}: 中文行约 {len(l)*ZH_PX}px 超宽')
                for ch in l:
                    if ch not in have:
                        problems.append(f'{where}: 字形缺失 {ch!r}')
            for l in c["en"]:
                if len(l) > MAX_EN_LINE:
                    problems.append(f'{where}: 英文行 {len(l)} 字符 > {MAX_EN_LINE}')
                if len(l) * EN_PX * 0.55 > MOVIE_W:
                    problems.append(f'{where}: 英文行约 {int(len(l)*EN_PX*0.55)}px 超宽')
                for ch in l:
                    if ch not in have:
                        problems.append(f'{where}: 字形缺失 {ch!r}')

    print(f"tracks: {len(tracks)}  cues: {total}  atlas glyphs: {len(have)}")
    if problems:
        print(f"problems: {len(problems)}")
        for p in problems[:40]:
            print("  -", p)
        raise SystemExit(1)
    else:
        print("no problems found")


if __name__ == "__main__":
    main()
