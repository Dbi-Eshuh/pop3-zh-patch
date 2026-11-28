"""Check PC dialog coverage against the original BF and every UTF-16 lookup call."""
from pathlib import Path
import configparser
import json
import os
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(os.environ.get('POP3_GAME_DIR', r'D:\steam\steamapps\common\Prince of Persia Two Thrones'))


def main():
    raw = (GAME/'POPData.bf').read_bytes()
    native = configparser.ConfigParser(interpolation=None, strict=False)
    native.optionxform = str
    native.read_string(raw[raw.index(b'; General information'):].decode('latin1'))
    sections = list(native)
    messages = sections[sections.index('MBInsertCD'):sections.index('MapNames')]
    translated = json.loads((ROOT/'data/ui/dialogs.json').read_text(encoding='utf-8'))
    assert set(translated) == set(messages), 'PC dialog sections are missing or unknown'
    for section, fields in translated.items():
        assert set(fields) == set(native[section]), section
        for key, text in fields.items():
            original = native[section][key]
            assert re.findall(r'%(?:\d+)?[sdu]', text) == re.findall(r'%(?:\d+)?[sdu]', original), (section, key)
            assert text and len(text) < 512 and '|' not in text.replace('||', ''), (section, key)
            assert any('\u4e00' <= c <= '\u9fff' for c in text), (section, key)
    # Labels live in a different source from MGB. These are the screenshot keys.
    assert native['VideoBackConfrim']['Text'].startswith('Changes were made to the graphics settings,')
    assert native['VideoApplyValidation']['Text'] == 'Do you want to keep this setting?'
    assert native['ConfirmQuit']['Text'] == 'Are you sure you want to quit||Prince of Persia?'
    assert translated['VideoBackConfrim']['Cancel'] == '取消'

    exe = (GAME/'POP3.EXE').read_bytes()
    pe = struct.unpack_from('<I', exe, 60)[0]
    count = struct.unpack_from('<H', exe, pe+6)[0]
    table = pe+24+struct.unpack_from('<H', exe, pe+20)[0]
    found = set()
    narrow = set()
    constructors = set()
    for i in range(count):
        at = table+40*i
        if exe[at:at+8].rstrip(b'\0') != b'.text':
            continue
        _, rva, size, offset = struct.unpack_from('<4I', exe, at+8)
        code = exe[offset:offset+size]
        for match in re.finditer(b'\xe8', code):
            at = match.start()
            if at+5 <= size:
                target = rva+at+5+struct.unpack_from('<i', code, at+1)[0]
                if target == 0x1B3F0:
                    found.add(rva+at)
                if target == 0x1B390 and 0x1FE00 < rva+at < 0x24800:
                    narrow.add(rva+at)
                    # The next call constructs a wstring from the returned text.
                    nxt = code.index(b'\xe8', at+5, at+28)
                    assert rva+nxt+5+struct.unpack_from('<i', code, nxt+1)[0] == 0x4D4940
                    constructors.add(rva+nxt)
    header = (ROOT/'src/d3d9-proxy/ui_actions.h').read_text(encoding='utf-8')
    patched = [int(rva, 16) for rva in re.findall(r'\{(0x[0-9A-F]+), 0x1B3F0,', header)]
    assert len(patched) == len(set(patched)) == 58
    assert set(patched) == found, 'a native PC text caller was omitted'
    for target, expected in [('1B390', narrow), ('4D4940', constructors)]:
        actual = {int(x,16) for x in re.findall(r'\{(0x[0-9A-F]+), 0x'+target+r',',header)}
        assert actual == expected and len(actual) == 16, 'ANSI dialog lookup/constructor pair omitted'
    print(f'PC dialogs: {len(translated)} groups, {sum(map(len, translated.values()))} fields, '
          f'format arguments, {len(found)} UTF-16 callers and {len(narrow)} ANSI conversion pairs passed')


if __name__ == '__main__':
    main()
