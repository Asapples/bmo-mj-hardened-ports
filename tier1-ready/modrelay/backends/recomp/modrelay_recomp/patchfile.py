"""The ModRelay patch description (modrelay-patch.json), shared by every platform.

Common keys: format, version, platform, mod, game, requires, seeds.
Switch adds module, hooks and svcs; 3DS adds files. README.md documents them.
"""
import hashlib
import json
from pathlib import Path

FORMAT = 'modrelay-patch'
VERSION = 1
NAME = 'modrelay-patch.json'
PLATFORMS = ('switch', '3ds')


def hexa(value):
    return f'{value:#x}'


def number(text):
    return int(text, 16) if isinstance(text, str) else int(text)


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write(directory, description):
    description = {'format': FORMAT, 'version': VERSION, **description}
    validate(description)
    path = Path(directory) / NAME
    path.write_text(json.dumps(description, indent=2) + '\n', encoding='utf-8')
    return path


def load(directory):
    """The description of a patch folder, checked against the files it ships."""
    directory = Path(directory)
    description = json.loads((directory / NAME).read_text(encoding='utf-8'))
    validate(description)
    for item in shipped(description):
        if digest(directory / item['file']) != item['sha256']:
            raise ValueError(f'{item["file"]} does not match {NAME}')
    return description


def shipped(description):
    if description['platform'] == 'switch':
        return [description['module']]
    return description['files']


def validate(description):
    if description.get('format') != FORMAT:
        raise ValueError(f'Not a {FORMAT} description')
    if description.get('version') != VERSION:
        raise ValueError(f'Unsupported {FORMAT} version {description.get("version")}; '
                         f'this toolkit reads version {VERSION}')
    if description.get('platform') not in PLATFORMS:
        raise ValueError(f'Unknown platform {description.get("platform")!r}')
    for key in ('mod', 'game', 'requires', 'seeds'):
        if key not in description:
            raise ValueError(f'{NAME} has no {key!r}')
    for item in shipped(description):
        if Path(item['file']).is_absolute() or '..' in Path(item['file']).parts:
            raise ValueError(f'Shipped files must stay inside the patch folder: {item["file"]}')
