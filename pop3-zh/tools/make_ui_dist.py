"""Package the UI patch, bilingual subtitles and reversible PowerShell installer."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(os.environ.get('POP3_GAME_DIR', r'D:\steam\steamapps\common\Prince of Persia Two Thrones'))
SUPPORTED_EXE_SHA256 = 'febbabb37d355ebbe51c4e8cd4172ad825870c759b529421f361a13339aa0941'


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(original_menu, game_dir=GAME):
    exe_path = game_dir / 'POP3.EXE'
    if exe_path.exists() and sha(exe_path) != SUPPORTED_EXE_SHA256:
        raise ValueError('the UTF-16 decoder patch has not been verified for this POP3.EXE')
    dest = ROOT / 'dist/pop3-zh-patch'
    payload = dest / 'payload'
    sources = [(ROOT/'build/d3d9.dll', 'd3d9.dll')]
    sources += [(ROOT/'build'/name, 'pop3zh/'+name) for name in ('subtitles.txt', 'font-atlas.bin')]
    sources += [(ROOT/'data/overlay.ini', 'pop3zh/overlay.ini')]
    sources += [(ROOT/'build/ui/ui-fonts.bin', 'pop3zh/ui-fonts.bin'),
                (ROOT/'data/fonts/OFL-NotoSerifSC.txt', 'pop3zh/OFL-NotoSerifSC.txt')]
    sources += [(p, 'Menu/ENGLISH/'+p.relative_to(ROOT/'build/ui').as_posix())
                for p in sorted((ROOT/'build/ui').rglob('*')) if p.suffix.lower() in ('.mft', '.mgb')]
    files = []
    for src, relative in sources:
        target = payload / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, target)
        entry = dict(path=relative, sha256=sha(src))
        if relative.startswith('Menu/ENGLISH/'):
            entry['original_sha256'] = sha(original_menu / relative.removeprefix('Menu/ENGLISH/'))
        files.append(entry)
    (dest/'manifest.json').write_text(json.dumps(dict(exe_sha256=SUPPORTED_EXE_SHA256, files=files), indent=2)+'\n', encoding='utf-8')
    # Windows PowerShell 5.1 needs a BOM to read Chinese messages as UTF-8.
    (dest/'install.ps1').write_text((ROOT/'tools/install_patch.ps1').read_text(encoding='utf-8'), encoding='utf-8-sig')
    installer = dest/'汉化安装器.exe'
    if not installer.exists() or sha(installer) != sha(ROOT/'build/pop3-zh-installer.exe'):
        shutil.copy2(ROOT/'build/pop3-zh-installer.exe', installer)
    shutil.copy2(ROOT/'docs/INSTALL.txt', dest/'README.txt')
    zip_path = dest.with_suffix('.zip')
    # Explicit list prevents stale experiment files entering a later package.
    with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED) as z:
        for path in [dest/'汉化安装器.exe', dest/'manifest.json', dest/'install.ps1', dest/'README.txt'] + [payload/e['path'] for e in files]:
            z.write(path, dest.name+'/'+path.relative_to(dest).as_posix())
    with zipfile.ZipFile(zip_path) as z:
        assert z.testzip() is None
    print(f'{zip_path}: {len(files)} payload files, {zip_path.stat().st_size:,} bytes')
    return dest


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--original-menu', type=Path, required=True)
    build(ap.parse_args().original_menu)
