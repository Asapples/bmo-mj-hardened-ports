"""Vertex tints for the native settings backdrop and its presentation-layer notices."""
# The two corners keep the original checker visible beneath the translucent tint.
# The accent also identifies passive notices against the moving race picture.
PALETTES = {
    'Neon':    ('74318c', '096664', '83ffdf'),
    'Glacier': ('15537e', '427985', 'b8f2ff'),
    'Ember':   ('893c26', '49243e', 'ffce83'),
}


def overlay_colors():
    colors = [('31363d', '16191f', 'ffdb32'), *PALETTES.values()]
    rows = ',\n'.join('    {' + ', '.join('0x' + rgb for rgb in row) + '}' for row in colors)
    return 'static const unsigned mk8_theme_colors[][3] = {\n' + rows + '\n};\n'
