import json, os, sys, re
from pathlib import Path
sys.stdout.reconfigure(encoding="utf-8")

ROOT = str(Path(__file__).resolve().parents[1])
CUES = os.path.join(ROOT, "data", "cues")
TR = os.path.join(ROOT, "data", "tr_zh.json")
OUT = os.path.join(ROOT, "build", "subtitles.txt")

MAX_ZH = 22          # chars per line at 1280 px reference
MAX_EN = 44
ZH_BREAK = "，。！？；：、—…」』）"
EN_BREAK = " ,.;:!?"


def wrap_zh(text, maxlen=MAX_ZH, maxlines=2):
    if len(text) <= maxlen:
        return [text]
    lines = []
    rest = text
    while rest and len(lines) < maxlines - 1:
        cut = -1
        # prefer a punctuation inside the window
        for i in range(min(len(rest), maxlen), 0, -1):
            if rest[i - 1] in ZH_BREAK:
                cut = i
                break
        if cut <= 0 or cut > maxlen:
            cut = maxlen
        # never start a line with closing punctuation
        while cut < len(rest) and rest[cut] in "，。！？；：、」』）":
            cut += 1
        lines.append(rest[:cut])
        rest = rest[cut:]
    if rest:
        lines.append(rest)
    return lines


def wrap_en(text, maxlen=MAX_EN):
    words = text.split()
    lines, cur = [], ""
    for w in words:
        cand = (cur + " " + w).strip()
        if len(cand) <= maxlen or not cur:
            cur = cand
        else:
            lines.append(cur)
            cur = w
    if cur:
        lines.append(cur)
    return lines


def build_track(name, cues, spec):
    merge = [tuple(m) for m in spec.get("_merge", [])]    # index -> (start, end) merged ranges
    merged = {}
    for a, b in merge:
        merged[a] = b
    zh = spec.get("zh", {})
    en_fix = spec.get("_en", {})
    out = []
    i = 0
    while i < len(cues):
        end_i = merged.get(i)
        if end_i:
            group = cues[i:end_i]
            start, stop = group[0]["start"], group[-1]["end"]
            text = " ".join(c["text"] for c in group)
        else:
            c = cues[i]
            start, stop = c["start"], c["end"]
            text = c["text"]
        en_text = en_fix.get(str(i), text)
        en_text = re.sub(r"\bjust just\b", "just", en_text)
        zh_text = zh.get(str(i))
        if zh_text is None:
            print(f"  ! missing zh for {name} cue {i}: {en_text}")
            zh_text = ""
        out.append({"start": start, "end": stop, "en": en_text, "zh": zh_text, "i": i,
                    "speaker": spec['speaker'][str(i)]})
        i = end_i if end_i else i + 1
    # keep every cue on screen long enough to read, without running into the next one
    MIN_SHOW = 0.9
    for k in range(len(out) - 1, -1, -1):
        c = out[k]
        want = c["start"] + MIN_SHOW
        if k + 1 < len(out):
            want = min(want, out[k + 1]["start"] - 0.04)
        if c["end"] < want:
            c["end"] = round(want, 2)
    return out


def fmt_time(t):
    return "%.2f" % t


def main():
    tr = json.load(open(TR, encoding="utf-8"))
    lines = ["# pop3zh bilingual subtitles for Prince of Persia: The Two Thrones",
             "# track <movie stem> / cue <start> <end> <speaker> / zh <line> / en <line>",
             ""]
    total = 0
    for name in sorted(tr.keys()):
        cue_file = os.path.join(CUES, name + ".en.json")
        if not os.path.exists(cue_file):
            print("missing cues for", name)
            continue
        cues = json.load(open(cue_file, encoding="utf-8"))["cues"]
        track = build_track(name, cues, tr[name])
        lines.append("track " + name)
        for c in track:
            lines.append("cue %s %s %s" % (fmt_time(c["start"]), fmt_time(c["end"]), c['speaker']))
            for l in wrap_zh(c["zh"]):
                if l.strip():
                    lines.append("zh " + l)
            for l in wrap_en(c["en"]):
                if l.strip():
                    lines.append("en " + l)
            total += 1
        lines.append("")
        print(f"{name}: {len(track)} cues")
    gameplay = json.load(open(os.path.join(ROOT, 'data', 'gameplay_subtitles.json'), encoding='utf-8'))
    for track in gameplay['tracks']:
        lines.append('track VOICE_' + track['id'])
        for c in track['cues']:
            speaker = c.get('speaker', track.get('speaker'))
            if not speaker:
                raise ValueError(f"missing speaker: {track['id']} @{c['start']}")
            lines.append('cue %.3f %.3f %s' % (c['start'], c['end'], speaker))
            lines.extend('zh ' + line for line in wrap_zh(c['zh'], maxlines=100))
            lines.extend('en ' + line for line in wrap_en(c['en']))
            total += 1
        lines.append('')
    open(OUT, "w", encoding="utf-8").write("\n".join(lines))
    print("written", OUT, total, "cues total")


if __name__ == "__main__":
    main()

