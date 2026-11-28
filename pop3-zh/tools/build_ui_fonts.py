"""Repack original glyphs + Noto Serif SC into the game's three font pages."""
from pathlib import Path
import argparse
import json
import struct
from PIL import Image, ImageDraw, ImageFont, ImageOps
from mft_parse_full import decode, encode

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'data/ui/font_sources'
PAGE_SIZE = 1024


def build(font_path, translations, out_dir):
    out_dir.mkdir(parents=True, exist_ok=True)
    signatures = json.loads((SOURCE / 'sources.json').read_text())
    pack = bytearray(b'P3ZHMFT1' + struct.pack('<I', 6))
    for size in (24, 54):
        f = decode((SOURCE / f'POP3_{size}.mft').read_bytes())
        originals = [ImageOps.flip(Image.open(SOURCE / f'POP3_{size}_{i}.png')) for i in range(3)]
        glyph_images = []
        for g in f['glyphs']:
            u, v, u1, v1 = g['f']
            page = int(u)
            w, h = originals[page].size
            box = tuple(round(z) for z in ((u-page)*w-.5, (v-page)*h-.5,
                                          (u1-page)*w-.5, (v1-page)*h-.5))
            glyph_images.append(originals[page].crop(box))
        have = {g['code'] for g in f['glyphs']}
        chars = sorted({c for k, v in translations.items() if not k.startswith('_') for c in v
                        if ord(c) >= 32 and ord(c) not in have})
        font = ImageFont.truetype(str(font_path), size)
        font.set_variation_by_axes([400 if size == 24 else 300])
        for ch in chars:
            left, top, right, bottom = font.getbbox(ch, anchor='ls')
            w, h = right-left, bottom-top
            im = Image.new('L', (w+1, h+1))
            ImageDraw.Draw(im).text((-left, -top), ch, font=font, fill=255, anchor='ls')
            glyph = dict(code=ord(ch), b2=w, b3=h, b4=left, b5=-top,
                         b6=round(font.getlength(ch)), f=[0.0]*4)
            hi, lo = divmod(ord(ch), 256)
            if f['tables'][hi] is None:
                f['tables'][hi] = [0]*256
            f['tables'][hi][lo] = len(f['glyphs'])
            f['glyphs'].append(glyph)
            glyph_images.append(im)
        pages = [Image.new('L', (PAGE_SIZE, PAGE_SIZE)) for _ in range(3)]
        used = [[1, 1] for _ in range(3)]
        x, y, row_h, page = 1, 1, 0, 0
        for g, im in zip(f['glyphs'], glyph_images):
            if x + im.width + 1 > PAGE_SIZE:
                x, y, row_h = 1, y+row_h+2, 0
            if y + im.height + 1 > PAGE_SIZE:
                x, y, row_h, page = 1, 1, 0, page+1
            if page >= 3:
                raise ValueError('font no longer fits the three native pages')
            pages[page].paste(im, (x, y))
            used[page][0] = max(used[page][0], x+im.width+1)
            used[page][1] = max(used[page][1], y+im.height+1)
            # Original UV rectangles include a half-pixel inset and a one-pixel
            # transparent edge. Preserve their sampled span when repacking.
            g['f'] = [page+(x+.5)/PAGE_SIZE, page+(y+.5)/PAGE_SIZE,
                      page+(x+im.width+.5)/PAGE_SIZE, page+(y+im.height+.5)/PAGE_SIZE]
            x += im.width+2
            row_h = max(row_h, im.height)
        # Keep native page IDs, but don't allocate 4 MiB RGBA textures for empty
        # pages. Power-of-two crops retain transparent glyph borders and filtering.
        dimensions = [(1 << (w-1).bit_length(), 1 << (h-1).bit_length()) for w,h in used]
        for g in f['glyphs']:
            p = int(g['f'][0]); w, h = dimensions[p]
            g['f'] = [p+(uv-p)*PAGE_SIZE/(w if i%2==0 else h) for i,uv in enumerate(g['f'])]
        pages = [im.crop((0,0,w,h)) for im,(w,h) in zip(pages,dimensions)]
        f['pages'] = dimensions
        raw = encode(f)
        assert encode(decode(raw)) == raw
        (out_dir / f'POP3_{size}.mft').write_bytes(raw)
        for i, im in enumerate(pages):
            sig = next(s for s in signatures if s['font']==size and s['page']==i)
            pack += struct.pack('<5I', sig['width'], sig['height'], sig['fnv1a'], *im.size)
            pack += ImageOps.flip(im).tobytes()
            im.save(out_dir / f'POP3_{size}_{i}.png')
        print(f'POP3_{size}: {len(f["glyphs"])} glyphs, pages {dimensions}')
    (out_dir.parent / 'ui-fonts.bin').write_bytes(pack)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--font', type=Path, default=Path('C:/Windows/Fonts/NotoSerifSC-VF.ttf'))
    ap.add_argument('--translations', type=Path, default=ROOT / 'data/ui/zh.json')
    ap.add_argument('--actions', type=Path, default=ROOT / 'data/ui/actions.json')
    ap.add_argument('--dialogs', type=Path, default=ROOT / 'data/ui/dialogs.json')
    ap.add_argument('--out', type=Path, default=ROOT / 'build/ui/Fonts')
    args = ap.parse_args()
    translations = json.loads(args.translations.read_text(encoding='utf-8'))
    actions = json.loads(args.actions.read_text(encoding='utf-8'))
    dialogs = json.loads(args.dialogs.read_text(encoding='utf-8'))
    mouse_keys = json.loads((ROOT/'data/ui/mouse_keys.json').read_text(encoding='utf-8'))
    dialog_text = {f'{section}.{key}': text for section, entries in dialogs.items() for key, text in entries.items()}
    build(args.font, translations | actions | dialog_text |
          {f'mouse.{i}': text for i, text in enumerate(mouse_keys)}, args.out)
    (args.out.parent/'mouse_keys.h').write_text(
        '// Generated by build_ui_fonts.py from data/ui/mouse_keys.json.\n'
        'static const wchar_t* const kUiMouseKeys[] = {\n' +
        ''.join('    L'+json.dumps(text, ensure_ascii=True)+',\n' for text in mouse_keys) +
        '};\n', encoding='ascii')
    # Compile the small action dictionary into the existing DLL; no runtime parser.
    rows = [f'    {{{json.dumps(k)}, L{json.dumps(v, ensure_ascii=True)}}},' for k, v in actions.items()]
    (args.out.parent/'actions.h').write_text(
        '// Generated by build_ui_fonts.py from data/ui/actions.json.\n'
        'static const struct { const char* key; const wchar_t* text; } kUiActions[] = {\n'
        + '\n'.join(rows) + '\n};\n', encoding='ascii')
    rows = [f'    {{{json.dumps(section)}, {json.dumps(key)}, L{json.dumps(text, ensure_ascii=True)}}},'
            for section, entries in dialogs.items() for key, text in entries.items()]
    (args.out.parent/'dialogs.h').write_text(
        '// Generated by build_ui_fonts.py from data/ui/dialogs.json.\n'
        'static const struct { const char* section; const char* key; const wchar_t* text; } kUiDialogs[] = {\n'
        + '\n'.join(rows) + '\n};\n', encoding='ascii')
