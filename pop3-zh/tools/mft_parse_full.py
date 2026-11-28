"""Read/write Magma fonts (0x81 embedded alpha or 0x8F external textures).

The u16 0xABCD marker follows the version; it is NOT part of the font name.
Glyph UVs encode page + local coordinate, with bottom-up texture pixels.
"""
from pathlib import Path
import argparse
import os
import struct

GLYPH = struct.Struct('<HBBbbB4f')
GAME_FONTS = Path(os.environ.get('POP3_FONTS_DIR', r'D:\steam\steamapps\common\Prince of Persia Two Thrones\Menu\ENGLISH\Fonts'))


class R:
    def __init__(self, data):
        self.d, self.o = data, 0

    def take(self, n):
        if n < 0 or self.o + n > len(self.d):
            raise ValueError(f'truncated MFT at 0x{self.o:X}: need {n} bytes')
        b = self.d[self.o:self.o + n]
        self.o += n
        return b

    def unpack(self, fmt):
        return struct.unpack(fmt, self.take(struct.calcsize(fmt)))


def decode(data):
    r = R(data)
    if r.take(11) != b'Magma Font\0':
        raise ValueError('not a Magma font')
    ver, marker = r.unpack('<HH')
    if ver not in (0x81, 0x8F) or marker != 0xABCD:
        raise ValueError(f'unsupported MFT version/marker: {ver:#x}/{marker:#x}')
    name_bytes = r.take(64)
    f = dict(ver=ver, marker=marker, name_bytes=name_bytes,
             name=name_bytes.split(b'\0')[0].decode('ascii'), size=len(data))
    f['ttf_bytes'] = r.take(r.unpack('<I')[0]) if ver >= 0x8F else b''
    f['wide32'] = r.unpack('<B')[0] if ver >= 0x8E else 0
    f['b49'] = r.unpack('<B')[0]
    f['b4a_4d'] = list(r.unpack('<4B')) if ver >= 0x8C else [0] * 4
    f['scratch'], count = r.unpack('<IH')
    f['glyphCount'] = count
    f['glyphOffset'] = r.o
    f['glyphs'] = []
    for _ in range(count):
        code, b2, b3, b4, b5, b6, *uv = GLYPH.unpack(r.take(GLYPH.size))
        f['glyphs'].append(dict(code=code, b2=b2, b3=b3, b4=b4, b5=b5, b6=b6, f=uv))
    f['tables'] = [list(r.unpack('<256H')) if r.unpack('<B')[0] else None for _ in range(256)]
    f['tail1'], f['tail2'], f['pageCount'] = r.unpack('<ffB')
    f['pages'] = [r.unpack('<HH') for _ in range(f['pageCount'])]
    if ver >= 0x82:
        f['texture_format'] = r.take(10)
        f['pixels'] = []
    else:
        f['texture_format'] = b''
        f['pixels'] = [r.take(w * h) for w, h in f['pages']]
    f['consumed'] = r.o
    if r.o != len(data):
        raise ValueError(f'unparsed MFT tail: {len(data) - r.o} bytes')
    for table in f['tables']:
        if table and any(i >= count for i in table):
            raise ValueError('glyph mapping points outside the glyph array')
    return f


def encode(f):
    ver = f['ver']
    out = bytearray(b'Magma Font\0' + struct.pack('<HH', ver, f['marker']) + f['name_bytes'])
    if ver >= 0x8F:
        out += struct.pack('<I', len(f['ttf_bytes'])) + f['ttf_bytes']
    if ver >= 0x8E:
        out += struct.pack('<B', f['wide32'])
    out += struct.pack('<B', f['b49'])
    if ver >= 0x8C:
        out += bytes(f['b4a_4d'])
    out += struct.pack('<IH', f['scratch'], len(f['glyphs']))
    for g in f['glyphs']:
        out += GLYPH.pack(*(g[k] for k in ('code', 'b2', 'b3', 'b4', 'b5', 'b6')), *g['f'])
    for table in f['tables']:
        out += b'\1' + struct.pack('<256H', *table) if table is not None else b'\0'
    out += struct.pack('<ffB', f['tail1'], f['tail2'], len(f['pages']))
    for w, h in f['pages']:
        out += struct.pack('<HH', w, h)
    out += f['texture_format'] if ver >= 0x82 else b''.join(f['pixels'])
    return bytes(out)


def parse(path):
    return decode(Path(path).read_bytes())


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('paths', nargs='*', type=Path)
    args = ap.parse_args()
    for p in args.paths or sorted(GAME_FONTS.glob('*.mft')):
        raw = p.read_bytes()
        f = decode(raw)
        assert encode(f) == raw, 'MFT round trip changed bytes'
        print(f'{p.name}: version={f["ver"]:#x}, glyphs={len(f["glyphs"])}, pages={f["pages"]}, round trip OK')
