"""Exercise the packaged installer/restore in an isolated copy of UI resources."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess
import time
import argparse

ROOT = Path(__file__).resolve().parents[1]
GAME = Path(os.environ.get('POP3_GAME_DIR', r'D:\steam\steamapps\common\Prince of Persia Two Thrones'))


def find_test_exe():
    if (GAME / 'POP3.EXE').exists():
        return GAME / 'POP3.EXE'
    for candidate in sorted((ROOT / 'work').rglob('POP3.EXE')):
        return candidate
    raise FileNotFoundError('POP3.EXE not found; set POP3_GAME_DIR')


def hashes(root):
    return {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in root.rglob('*') if p.is_file() and 'patch-backup' not in p.parts}


def main(previous_package=None):
    exe_source = find_test_exe()
    package = ROOT / 'dist/pop3-zh-patch'
    sandbox = ROOT / 'work' / f'installer-test-{time.time_ns()}'
    shutil.copytree(ROOT / 'work/handoff-original/Menu', sandbox / 'Menu/ENGLISH')
    shutil.copy2(exe_source, sandbox / 'POP3.EXE')
    (sandbox / 'pop3zh').mkdir()
    (sandbox / 'd3d9.dll').write_bytes(b'previous subtitle DLL')
    (sandbox / 'pop3zh/overlay.ini').write_text('movie_px=29\nbottom=0.23\nforce_windowed=1\nwin_w=2560\nprobe=1\n', encoding='utf-8')
    # Display choices belong to the patch; native settings and saves are untouched.
    (sandbox/'POP3Config.ini').write_text('[POP3PC]\nFullscreen=1\n')
    (sandbox/'Hardware.ini').write_bytes(b'original hardware settings')
    (sandbox/'POP3Profiles/PLAYER').mkdir(parents=True)
    (sandbox/'POP3Profiles/PLAYER/Profile.DAT').write_bytes(b'original player profile')
    before = hashes(sandbox)

    def run(*args, success=True):
        p = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                            str(package/'install.ps1'), '-GameDir', str(sandbox), *args],
                           capture_output=True, text=True)
        assert (p.returncode == 0) == success, p.stdout + p.stderr

    run()
    installed = hashes(sandbox)
    manifest = json.loads((package/'manifest.json').read_text())
    for entry in manifest['files']:
        if entry['path'] != 'pop3zh/overlay.ini':
            assert installed[entry['path']] == entry['sha256']
    settings = (sandbox/'pop3zh/overlay.ini').read_text()
    assert 'movie_px' not in settings and 'dialogue_height=0.033' in settings and 'movie_height=0.045\n' in settings
    assert 'dialogue_bottom=0.23' in settings
    assert 'force_windowed=1' in settings
    run()  # Upgrade must not replace original backups.
    assert hashes(sandbox) == installed
    run('-Borderless', '0')
    assert 'force_windowed=0' in (sandbox/'pop3zh/overlay.ini').read_text()
    for relative in ('POP3Config.ini','Hardware.ini','POP3Profiles/PLAYER/Profile.DAT'):
        assert hashes(sandbox)[relative] == before[relative]
    run('-Borderless', '1')
    assert hashes(sandbox) == installed
    run('-DialogueSize','3.5','-DialogueBottom','25','-MovieSize','1.5','-MovieBottom','5')
    settings = (sandbox/'pop3zh/overlay.ini').read_text()
    for entry in ('dialogue_height=0.035','dialogue_bottom=0.25','movie_height=0.015','movie_bottom=0.05'):
        assert entry in settings
    run()
    assert (sandbox/'pop3zh/overlay.ini').read_text() == settings
    run('-DialogueSize','3.3','-DialogueBottom','3','-MovieSize','4.5','-MovieBottom','3')
    installed = hashes(sandbox)
    run('-DialogueSize','0',success=False)
    assert hashes(sandbox) == installed
    run('-MovieSize','0.1',success=False)
    assert hashes(sandbox) == installed
    # An older package's recorded installed hash must permit a real upgrade.
    menu = sandbox/'Menu/ENGLISH/P3Main.mgb'
    menu.write_bytes(menu.read_bytes()+b'previous release')
    state_path = sandbox/'pop3zh/patch-backup/state.json'
    state = json.loads(state_path.read_text(encoding='utf-8-sig'))
    for entry in state:
        if entry['path'] == 'Menu/ENGLISH/P3Main.mgb':
            entry['installed_sha256'] = hashlib.sha256(menu.read_bytes()).hexdigest()
    state_path.write_text(json.dumps(state), encoding='utf-8')
    run()
    assert hashes(sandbox) == installed
    run('-Restore')
    assert hashes(sandbox) == before, 'restore did not reproduce the original files'
    run('-Restore')  # Repeated restore is harmless and preserves the backups.
    assert hashes(sandbox) == before
    # A clean first install defaults to native mode; the checkbox can opt in.
    clean = ROOT / 'work' / f'installer-native-中文 & space-{time.time_ns()}'
    shutil.copytree(ROOT/'work/handoff-original/Menu', clean/'Menu/ENGLISH')
    shutil.copy2(exe_source, clean/'POP3.EXE')
    old_sandbox = sandbox
    sandbox = clean
    pristine = hashes(sandbox)
    run()  # No previous settings and no CLI override: native mode is the default.
    assert 'force_windowed=0' in (sandbox/'pop3zh/overlay.ini').read_text()
    run('-Borderless', '1')
    assert 'force_windowed=1' in (sandbox/'pop3zh/overlay.ini').read_text()
    run('-Restore')
    assert hashes(sandbox) == pristine
    sandbox = old_sandbox
    # A corrupted/non-Magma font file must fail before installing anything.
    font_file = sandbox/'Menu/ENGLISH/Fonts/POP3_24.mft'
    font_file.write_bytes(b'CORRUPTED_NOT_MAGMA_FONT')
    modified = hashes(sandbox)
    run(success=False)
    assert hashes(sandbox) == modified
    # A valid non-Steam edition (different EXE hash or minor MGB difference) must
    # succeed in compatibility mode while preserving full backup & restore.
    font_file.write_bytes((ROOT/'work/handoff-original/Menu/Fonts/POP3_24.mft').read_bytes())
    (sandbox/'POP3.EXE').write_bytes((sandbox/'POP3.EXE').read_bytes() + b'UBISOFT_CONNECT_EDITION')
    ubisoft_before = hashes(sandbox)
    run()
    run('-Restore')
    assert hashes(sandbox) == ubisoft_before
    shutil.copy2(exe_source, sandbox/'POP3.EXE')
    # A real previous release uses a different resource directory. Exercise its
    # script and backups, including a file that predates the original install.
    if previous_package:
        new_package = package
        old_manifest = json.loads((previous_package/'manifest.json').read_text())
        old_ini = next(e['path'] for e in old_manifest['files'] if e['path'].endswith('/overlay.ini'))
        legacy_name = old_ini.split('/')[0]
        sandbox = ROOT/'work'/f'installer-migration-中文-{time.time_ns()}'
        shutil.copytree(ROOT/'work/handoff-original/Menu', sandbox/'Menu/ENGLISH')
        shutil.copy2(exe_source, sandbox/'POP3.EXE')
        (sandbox/legacy_name).mkdir()
        (sandbox/old_ini).write_text('movie_px=29\nforce_windowed=1\n', encoding='utf-8')
        (sandbox/'d3d9.dll').write_bytes(b'pre-existing renderer')
        initial = hashes(sandbox)
        package = previous_package
        run()
        original_menu = (sandbox/'Menu/ENGLISH/P3Main.mgb').read_bytes()
        (sandbox/'Menu/ENGLISH/P3Main.mgb').write_bytes(b'unexpected menu')
        package = new_package
        run(success=False)
        assert (sandbox/legacy_name/'patch-backup/state.json').exists()
        assert not (sandbox/'pop3zh').exists(), 'migration ran before resource checks'
        (sandbox/'Menu/ENGLISH/P3Main.mgb').write_bytes(original_menu)
        run()
        assert not (sandbox/legacy_name).exists()
        ini = (sandbox/'pop3zh/overlay.ini').read_text()
        assert 'movie_px' not in ini and 'movie_height=0.045\n' in ini and 'force_windowed=1' in ini
        assert legacy_name not in ini
        migrated = hashes(sandbox)
        run()
        assert hashes(sandbox) == migrated
        run('-Restore')
        assert hashes(sandbox) == initial, 'migration discarded original backup bytes'
        run()
        assert not (sandbox/legacy_name).exists(), 'reinstall kept retired files'
        run('-Restore')
        assert hashes(sandbox) == initial
        print('Previous-release migration: settings, original backup bytes, repeat install and restore passed')
    print('Installer checks passed: clean install, upgrade, display checkbox, Unicode paths, native settings/saves, exact restore')
    print(f'Isolated evidence: {sandbox}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--previous-package', type=Path)
    main(parser.parse_args().previous_package)
