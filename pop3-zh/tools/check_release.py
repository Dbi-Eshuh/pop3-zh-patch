"""Audit ZIP names, metadata and decompressed bytes for supplied identifying text."""
from pathlib import Path
import argparse
import hashlib
import json
import zipfile


def check(path, terms):
    needles = [(i, term.encode(encoding).lower()) for i, term in enumerate(terms, 1)
               for encoding in ('utf-8', 'utf-16le', 'utf-16be', 'gb18030')]

    def clean(data, location):
        lowered = data.lower()
        for index, needle in needles:
            if needle in lowered:
                raise ValueError(f'Identifying term #{index} found in {location}')

    clean(path.name.encode(), 'archive filename')
    with zipfile.ZipFile(path) as archive:
        assert archive.testzip() is None
        clean(archive.comment, 'archive comment')
        files = {info.filename: archive.read(info) for info in archive.infolist()}
        for info in archive.infolist():
            clean(info.filename.encode(), 'entry filename')
            clean(info.extra + info.comment, 'entry metadata')
            clean(files[info.filename], info.filename)
        prefix = path.stem + '/'
        manifest = json.loads(files[prefix+'manifest.json'])
        expected = {prefix+name for name in ('manifest.json', 'README.txt', 'install.ps1', '汉化安装器.exe')}
        for entry in manifest['files']:
            name = prefix+'payload/'+entry['path']
            expected.add(name)
            assert hashlib.sha256(files[name]).hexdigest() == entry['sha256'], name
        assert set(files) == expected, 'unlisted files present in distribution'
    print(f'Release audit passed: {len(files)} files, names/metadata/decompressed bytes, '
          f'{len(terms)} terms in four encodings, manifest hashes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('terms', nargs='+')
    args = parser.parse_args()
    check(args.archive, args.terms)
