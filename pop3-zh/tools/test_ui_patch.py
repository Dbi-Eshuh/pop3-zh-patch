"""Regression checks for font serialization, Unicode coverage and exact MGB slots."""
from pathlib import Path
import json
import struct
from PIL import Image, ImageOps
from mft_parse_full import decode, encode
from build_ui_text import patch_bytes, ROOT
from mgb_parse import parse_file


def main():
    translations = json.loads((ROOT / 'data/ui/zh.json').read_text(encoding='utf-8'))
    actions = json.loads((ROOT / 'data/ui/actions.json').read_text(encoding='utf-8'))
    dialogs = json.loads((ROOT / 'data/ui/dialogs.json').read_text(encoding='utf-8'))
    mouse_keys = json.loads((ROOT / 'data/ui/mouse_keys.json').read_text(encoding='utf-8'))
    resources = json.loads((ROOT / 'data/ui/mgb_strings.json').read_text(encoding='utf-8'))
    camera = r'\d17\ \d18\ \nto center camera'
    token_users = {s['text'] for r in resources.values() for s in r['strings']
                   if '\\d17\\' in s['text'] or '\\d18\\' in s['text']}
    assert token_users == {camera}, 'camera-specific tokens are shared by another prompt'
    for size in (24, 54):
        source = ROOT / f'data/ui/font_sources/POP3_{size}.mft'
        raw = source.read_bytes()
        original = decode(raw)
        assert len(original['glyphs']) == 188  # Includes 17 symbols omitted by the old parser.
        assert encode(original) == raw
        built = decode((ROOT / f'build/ui/Fonts/POP3_{size}.mft').read_bytes())
        assert len(built['pages']) == 3
        for text in [*(translations | actions).values(),
                     *(text for entries in dialogs.values() for text in entries.values()), *mouse_keys]:
            for ch in text:
                if ord(ch) < 32 or text == translations['_note']:
                    continue
                table = built['tables'][ord(ch) >> 8]
                assert table is not None and table[ord(ch)&255], repr(ch)
                glyph = built['glyphs'][table[ord(ch)&255]]
                assert glyph['code'] == ord(ch)
                assert all(0 <= uv < 3 for uv in glyph['f'])
        for hi, table in enumerate(original['tables']):
            if table is not None:
                for lo, idx in enumerate(table):
                    if idx:
                        assert built['tables'][hi][lo] == idx
        # Cropping atlas pages must preserve every original western glyph/icon.
        original_pages = [ImageOps.flip(Image.open(ROOT/f'data/ui/font_sources/POP3_{size}_{p}.png')) for p in range(3)]
        built_pages = [Image.open(ROOT/f'build/ui/Fonts/POP3_{size}_{p}.png') for p in range(3)]
        assert [p.size for p in built_pages] == built['pages']
        def crop(glyph, pages):
            u,v,u1,v1 = glyph['f']; p = int(u); w,h = pages[p].size
            box = tuple(round(n) for n in ((u-p)*w-.5,(v-p)*h-.5,(u1-p)*w-.5,(v1-p)*h-.5))
            return pages[p].crop(box).tobytes()
        for i,glyph in enumerate(original['glyphs']):
            assert crop(glyph,original_pages) == crop(built['glyphs'][i],built_pages), glyph['code']
        try:
            decode(raw[:-1])
            raise AssertionError('truncated font accepted')
        except ValueError:
            pass
    # No terminator is stored in MGB. The byte after a slot may be any value.
    slot = lambda s: struct.pack('<I', len(s)) + s.encode('utf-16le')
    blob = b'prefix' + slot('Quit') + b'\x01\xff' + slot('Quit') + b'tail'
    translated, hits = patch_bytes(blob, {'Quit': '退出'})
    assert hits == {'Quit': 2} and len(translated) == len(blob)
    assert translated == b'prefix' + slot('退出\0\0') + b'\x01\xff' + slot('退出\0\0') + b'tail'
    for bad in ({'Quit': '不能放进原槽位'}, {'Cost %d': '价格'}, {'Press ¹': '按空格键'}):
        try:
            patch_bytes(b'', bad)
            raise AssertionError('invalid translation accepted')
        except ValueError:
            pass
    # The reported beam tutorial contains U+00B9, which the old ASCII parser lost.
    source = ROOT/'work/handoff-original/Menu/US/T110.MGB'
    beam = 'Move \\d2\\ towards gap and press ¹ to jump from the Beam'
    assert beam in {s['text'] for s in parse_file(source)}
    assert beam in translations
    built = (ROOT/'build/ui/US/T110.MGB').read_bytes()
    assert beam.encode('utf-16le') not in built
    assert translations[beam].encode('utf-16le') in built
    # Both columns of the reported combo page were filtered out: CRLF in names,
    # and box-drawing control tokens in the matching input/condition column.
    source = ROOT/'work/handoff-original/Menu/P3InGame.mgb'
    names = "Triple slash\r\nFurious slash\r\nAsha's fury\r\nDagger charge attack"
    inputs = '┴┴┴\r\n┴┴┴┴\r\n(Enemy on floor)┴\r\n(Hold)┴'
    extracted = {s['text'] for s in parse_file(source)}
    built = (ROOT/'build/ui/P3InGame.mgb').read_bytes()
    for text in (names, inputs):
        assert text in extracted and text in translations
        assert text.encode('utf-16le') not in built
        assert translations[text].encode('utf-16le') in built
    for bad in ({inputs: translations[inputs].replace('┴', '', 1)},
                {'Hold ┼┴\r\nTap ┬': '按住 ┴┼\r\n轻按 ┬'},
                {names: '三连斩\r\n狂怒斩'}):
        try:
            patch_bytes(b'', bad)
            raise AssertionError('changed combo buttons or rows accepted')
        except ValueError:
            pass
    print('UI patch checks passed: both fonts, all translated characters, symbols, MGB boundaries and tokens')


if __name__ == '__main__':
    main()
