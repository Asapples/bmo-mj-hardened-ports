"""Copies third-party license texts into a build output's licenses/ folder.

    python licenses.py <destination> <file>...

Each file is a name from ModRelay/licenses/ or a path to another notice;
"source=name" stores it under another name.
The destination folder is recreated, so it lists exactly what was asked.
"""
import shutil
import sys
from pathlib import Path

LICENSES = Path(__file__).resolve().parents[1] / 'licenses'


def copy_licenses(destination, names):
    destination = Path(destination)
    shutil.rmtree(destination, ignore_errors=True)
    destination.mkdir(parents=True)
    for name in names:
        name, _, renamed = name.partition('=')
        source = Path(name) if Path(name).is_absolute() else LICENSES / name
        shutil.copyfile(source, destination / (renamed or source.name))


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    copy_licenses(sys.argv[1], sys.argv[2:])
