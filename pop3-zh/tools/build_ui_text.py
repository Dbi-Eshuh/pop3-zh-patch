"""Replace length-prefixed UTF-16 MGB strings without moving any resource bytes."""
from pathlib import Path
import argparse
from collections import Counter
import json
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
TOKENS = re.compile(r'\\[dp]\d+\\|%(?:\d+\$)?[dsf]|[\u00b3-\u00be\u2500-\u257f]')


def patch_bytes(data, translations):
    out = bytearray(data)
    hits = Counter()
    for src, dst in translations.items():
        if src.startswith('_'):
            continue
        if Counter(TOKENS.findall(src)) != Counter(TOKENS.findall(dst)):
            raise ValueError(f'changed control/format tokens: {src!r}')
        # Each combo row corresponds to the name/inputs in the adjacent column.
        if '\r\n' in src and ([TOKENS.findall(row) for row in src.split('\r\n')] !=
                              [TOKENS.findall(row) for row in dst.split('\r\n')]):
            raise ValueError(f'changed combo rows or button order: {src!r}')
        old, new = src.encode('utf-16le'), dst.encode('utf-16le')
        if len(new) > len(old):
            raise ValueError(f'translation exceeds original slot: {src!r}')
        pattern = struct.pack('<I', len(old) // 2) + old
        start = 0
        while (pos := data.find(pattern, start)) >= 0:
            # Keep the allocation length and all later offsets. A terminating NUL
            # ends the visible text, so padding does not alter centered layout.
            out[pos + 4:pos + 4 + len(old)] = new.ljust(len(old), b'\0')
            hits[src] += 1
            start = pos + len(pattern)
    assert len(out) == len(data)
    return bytes(out), hits


def build(source, translations, out_dir):
    covered = Counter()
    files = []
    for path in sorted(source.rglob('*')):
        if path.suffix.lower() != '.mgb':
            continue
        data, hits = patch_bytes(path.read_bytes(), translations)
        if hits:
            dest = out_dir / path.relative_to(source)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            covered.update(hits)
            files.append(dict(file=path.relative_to(source).as_posix(), replacements=sum(hits.values())))
    missing = set(k for k in translations if not k.startswith('_')) - covered.keys()
    if missing:
        raise ValueError(f'translations not found in original resources: {sorted(missing)}')
    report = dict(translations=len(covered), replacements=sum(covered.values()), files=files)
    (out_dir / 'text-report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(f'{len(covered)} translations / {sum(covered.values())} occurrences / {len(files)} MGB files')
    return report


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--source', type=Path, required=True, help='original Menu/ENGLISH directory')
    ap.add_argument('--out', type=Path, default=ROOT / 'build/ui')
    ap.add_argument('--translations', type=Path, default=ROOT / 'data/ui/zh.json')
    args = ap.parse_args()
    build(args.source, json.loads(args.translations.read_text(encoding='utf-8')), args.out)
