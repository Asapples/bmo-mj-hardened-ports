"""Embed the same fonts and Steam artwork used by the Windows resources."""
from pathlib import Path
import sys
root, output = map(Path, sys.argv[1:])
assets = {101: 'Cinzel.ttf', 102: 'Manrope.ttf', 105: 'Steam.png'}
parts = ['#include "ui/host_assets.hpp"\nnamespace modrelay::host {']
for key, name in assets.items():
    data = (root / name).read_bytes()
    parts.append(f'alignas(16) static const unsigned char a{key}[] = {{' +
                 ','.join(str(x) for x in data) + '};')
parts.append('Asset host_asset(int id) { switch(id) {')
for key in assets:
    parts.append(f'case {key}: return {{a{key},sizeof(a{key})}};')
parts.append('default: return {}; }} }\n')
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text('\n'.join(parts), encoding='utf-8')
