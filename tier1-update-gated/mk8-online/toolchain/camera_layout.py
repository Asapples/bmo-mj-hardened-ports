"""Derive Camera panels from MK8 4.0.1's own wide driving-assist button."""

import hashlib
import struct

RACE_SHA256 = 'fc0cf13f8d3ce2f93d916f6645aa3171b5b1780b281ca1434a2b94050815c3a4'
KART_LAYOUTS = {'mn_CharaKartSlct_Single': 1, 'mn_CharaKartSlct_WiFi': 2, 'mn_CharaKartSlct_Multi': 4}
PAUSE_LAYOUTS = {'rc_Pause_Sg_00': 4, 'rc_Pause_Cmn_00': 1}
BUTTON = 'rc_L_SwitchBtnText_00'
STICK = 'NXBtnIconStick_00^q'
ARROWS = 'tc_BackArrow_Base_00^s'
STICK_SLOT = 'HandleAssistPic_00^s'
ARROW_SLOT = 'HandleAssistPic_01^s'
PRIVATE_ARROW = 'CamArrow_00^s'
PLAYER_COLORS = ((255, 205, 0), (73, 204, 255), (255, 134, 139), (139, 237, 85))
# Each icon reuses a texture slot belonging to an omitted assist pictogram.
MODE_ART = (
    ('P_CameraKart', 'P_ChangeKartIcon_00', 'ChangeKartIcon_00^t', 'AutoAccelerator_01^s', 'CamKart_00^t', 1, (64, 64)),
    ('P_CameraDriver', 'P_People_00', 'tc_SettingsIcon_People^t', 'HandleAssistPic_02^t', 'CamDriver_00^s', 4, (16, 32)),
)
BEGIN = b'pas1\x08\0\0\0'
END = b'pae1\x08\0\0\0'


def _name(section):
    return section[12:36].partition(b'\0')[0].decode('ascii')


def _pane_index(parts, kind, name):
    matches = [i for i, section in enumerate(parts) if section[:4] == kind and _name(section) == name]
    if len(matches) != 1:
        raise ValueError(f'Camera layout expected one {name} pane')
    return matches[0]


def _children_end(parts, parent):
    first = parent+1
    if parts[first][:4] == b'usd1':
        first += 1
    if parts[first] != BEGIN:
        raise ValueError('Camera layout parent has no children')
    depth = 0
    for i in range(first, len(parts)):
        depth += (parts[i] == BEGIN) - (parts[i] == END)
        if not depth:
            return i
    raise ValueError('Unbalanced Camera layout')


def _layout(original, parts):
    header = bytearray(original[:20])
    struct.pack_into('<IH', header, 12, 20+sum(map(len, parts)), len(parts))
    return bytes(header) + b''.join(parts)


def _pack_yaz0(items):
    from settings_layout import pack_entries
    packed = pack_entries(items)
    return b'Yaz0' + struct.pack('>I', len(packed)) + bytes(8) + b''.join(
        b'\xff'+packed[i:i+8] for i in range(0, len(packed), 8)
    )


def _text(template, name, default, x, y, width, size):
    # The stock text box uses a fixed UTF-16 buffer starting at 0xa8.
    offset, = struct.unpack_from('<I', template, 100)
    if offset != 168 or offset+struct.unpack_from('<H', template, 84)[0] != len(template):
        raise ValueError('Camera label font layout changed')
    encoded = (default+'\x00').encode('utf-16-le').ljust(96, b'\0')
    out = bytearray(template[:offset])+encoded
    out[12:36] = name.encode().ljust(24, b'\0')
    struct.pack_into('<I', out, 4, len(out))
    struct.pack_into('<2f', out, 44, x, y)
    struct.pack_into('<2f', out, 76, width, 32)
    struct.pack_into('<2H', out, 84, len(encoded), len(encoded))
    struct.pack_into('<2f', out, 112, size*.82, size)
    return out


def _art_resources(archive):
    from settings_layout import entries, sections, yaz0
    resources = [value for _, _, value in entries(yaz0(archive))]
    layout, = [value for value in resources if value[:4] == b'FLYT']
    texture, = [value for value in resources if value[:4] == b'BNTX']
    return [s for _, s in sections(layout)], texture


def _picture(parts, source, name, size, material):
    picture = bytearray(parts[_pane_index(parts, b'pic1', source)])
    picture[12:36] = name.encode().ljust(24, b'\0')
    struct.pack_into('<2f', picture, 44, 0, 0)
    struct.pack_into('<2f', picture, 68, 1, 1)
    struct.pack_into('<2f', picture, 76, size, size)
    struct.pack_into('<H', picture, 100, material)
    return picture


def _materials(table):
    count, = struct.unpack_from('<H', table, 8)
    offsets = struct.unpack_from(f'<{count}I', table, 12)
    return [table[lo:hi] for lo, hi in zip(offsets, (*offsets[1:], len(table)))]


def _material_table(table, materials):
    offset = 12+4*len(materials)
    out = bytearray(table[:12])
    for material in materials:
        out += struct.pack('<I', offset)
        offset += len(material)
    out += b''.join(materials)
    struct.pack_into('<IH', out, 4, len(out), len(materials))
    return out


def _replace_art(art, donor, name, slot, alias, dimensions):
    from settings_layout import rename_texture, texture
    source_at, source_pixels, source_size = texture(donor, name)
    target_at, target_pixels, slot_size = texture(art, slot)
    if source_size > slot_size or struct.unpack_from('<2I', donor, source_at+36) != dimensions:
        raise ValueError(f'Camera artwork does not match its private slot: {name}')
    art[target_at+16:target_at+96] = donor[source_at+16:source_at+96]
    art[target_pixels:target_pixels+source_size] = donor[source_pixels:source_pixels+source_size]
    rename_texture(art, target_at, alias)


def _camera_button(archive, control, back, donors, name, color):
    from settings_layout import entries, name_hash, pane, sections, yaz0
    src = {key: value for key, _, value in entries(yaz0(archive))}
    original = src[name_hash('blyt/'+BUTTON+'.bflyt')]
    parts = [s for _, s in sections(original)]
    root = _pane_index(parts, b'pan1', 'RootPane')
    blur = _pane_index(parts, b'wnd1', 'W_Blur_01')
    face = _pane_index(parts, b'pan1', 'N_IconText_00')
    face_end = _children_end(parts, face)
    template = parts[_pane_index(parts, b'txt1', 'T_BtnText_00')]
    tables = [s for s in parts[:root] if s[:4] in (b'lyt1', b'txl1', b'fnl1', b'mat1')]
    txl = next(i for i, s in enumerate(tables) if s[:4] == b'txl1')
    textures = [(STICK_SLOT, STICK), (ARROW_SLOT, PRIVATE_ARROW)] + [(item[3], item[4]) for item in MODE_ART]
    for slot, alias in textures:
        old = slot.encode()+b'\0'
        replacement = (alias.encode()+b'\0').ljust(len(old), b'\0')
        if tables[txl].count(old) != 1 or len(replacement) != len(old):
            raise ValueError(f'Camera selector texture slot changed: {slot}')
        tables[txl] = tables[txl].replace(old, replacement)
    stick_parts, stick_texture = _art_resources(control)
    arrow_parts, arrow_texture = _art_resources(back)
    icon = _picture(stick_parts, 'P_Stick_00', 'P_CameraStick', 24, 36)
    mi = next(i for i, s in enumerate(tables) if s[:4] == b'mat1')
    mats = _materials(tables[mi])
    donor_pane = 'P_Arrow_Base_00'
    donor = arrow_parts[_pane_index(arrow_parts, b'pic1', donor_pane)]
    donor_index, = struct.unpack_from('<H', donor, 100)
    donor_materials = _materials(next(s for s in arrow_parts if s[:4] == b'mat1'))
    material = bytearray(donor_materials[donor_index])
    if material[:28].partition(b'\0')[0] != donor_pane.encode() or struct.unpack_from('<H', material, 44)[0] != 0:
        raise ValueError('Back button arrow material changed')
    # The left and mirrored right arrow use the same private texture slot.
    struct.pack_into('<H', material, 44, 3)
    left = _picture(arrow_parts, donor_pane, 'P_CameraArrowL', 17, len(mats))
    right = _picture(arrow_parts, donor_pane, 'P_CameraArrowR', 17, len(mats))
    click = _picture(arrow_parts, donor_pane, 'P_CameraClick', 14, len(mats))
    struct.pack_into('<f', click, 64, 90)
    click[8] &= ~1
    for offset in range(104, 136, 8):
        u, = struct.unpack_from('<f', right, offset)
        struct.pack_into('<f', right, offset, 1-u)
    mats.append(material)
    for sprite in (icon, left, right):
        sprite[84:100] = bytes((*color, 255))*4
    click[84:100] = bytes((*(channel*9//10 for channel in color), 255))*4
    letter = _text(template, 'T_CameraStick', 'R', 0, 0, 28, 13)
    letter[104:112] = bytes((*color, 255))*2
    mode_icons, mode_textures = [], []
    for spec, arc in zip(MODE_ART, donors):
        pane_name, donor_name, donor_tex, slot, alias, tex_index, dimensions = spec
        donor_parts, donor_image = _art_resources(arc)
        donor_pic = donor_parts[_pane_index(donor_parts, b'pic1', donor_name)]
        source_index, = struct.unpack_from('<H', donor_pic, 100)
        source_mats = _materials(next(q for q in donor_parts if q[:4] == b'mat1'))
        mat = bytearray(source_mats[source_index])
        struct.pack_into('<H', mat, 44, tex_index)
        pic = _picture(donor_parts, donor_name, pane_name, 24, len(mats))
        pic[84:100] = bytes([255])*16
        pic[8] &= ~1
        mode_icons.append(pic)
        mode_textures.append((donor_image, donor_tex, slot, alias, dimensions))
        mats.append(mat)
    tables[mi] = _material_table(tables[mi], mats)
    # Keep the native bevel, blur, shadow and highlight. The assist-specific icons
    # and their animations belong to the original button and are left out.
    panes = [parts[root], BEGIN, pane(b'pan1', 'N_CameraFrame'), BEGIN,
             *parts[blur:_children_end(parts, blur)+1], *parts[face:face_end+1], END,
             left, right, icon, letter, click, *mode_icons,
             _text(template, 'T_CameraMode', '3rd person', 0, 0, 154, 23), END]
    files = [(key, value) for key, value in src.items() if value[:4] == b'BNTX']
    if len(files) != 1:
        raise ValueError('Camera button expected one native texture')
    key, art = files[0]
    art = bytearray(art)
    _replace_art(art, stick_texture, STICK, STICK_SLOT, STICK, (40, 40))
    _replace_art(art, arrow_texture, ARROWS, ARROW_SLOT, PRIVATE_ARROW, (44, 22))
    for asset in mode_textures:
        _replace_art(art, *asset)
    files[0] = key, bytes(art)
    files.append((name_hash('blyt/'+name+'.bflyt'), _layout(original, tables+panes)))
    return _pack_yaz0(files)


def _add_slots(archive, layout_name, button_name, count):
    from settings_layout import entries, name_hash, pane, sections, yaz0
    src = {key: value for key, _, value in entries(yaz0(archive))}
    key = name_hash('blyt/'+layout_name+'.bflyt')
    original = src[key]
    parts = [s for _, s in sections(original)]
    root = _pane_index(parts, b'pan1', 'RootPane')
    at = _children_end(parts, root)
    for seat in range(count):
        slot = bytearray(pane(b'prt1', f'L_CameraMode_0{seat}', reference=button_name[:-1]+str(seat), visible=False))
        struct.pack_into('<2f', slot, 76, 320, 100)
        parts.insert(at+seat, slot)
    src[key] = _layout(original, parts)
    return _pack_yaz0(src.items())


def _patch(archive, layouts, name, source, control, back, donors):
    from settings_layout import entries, pack_entries
    contents = {key: value for key, _, value in entries(archive)}
    for layout, count in layouts.items():
        key = layout+'.szs'
        contents[key] = _add_slots(contents[key], layout, name, count)
    for seat, color in enumerate(PLAYER_COLORS):
        part=name[:-1]+str(seat)
        contents[part+'.szs'] = _camera_button(source, control, back, donors, part, color)
    return pack_entries(contents.items())


def prepare(menu, common, imported_race):
    """Return private menu and pause archives while leaving game inputs intact."""
    from settings_layout import entries
    race = imported_race.read_bytes()
    if hashlib.sha256(race).hexdigest() != RACE_SHA256:
        raise ValueError('Camera selector requires verified MK8 4.0.1 race assets')
    originals = {key: value for key, _, value in entries(race)}
    button = originals[BUTTON+'.szs']
    control = originals['rc_Control_00.szs']
    common_parts = {key: value for key, _, value in entries(common)}
    menu_parts = {key: value for key, _, value in entries(menu)}
    back = common_parts['cm_L_BackBtn_00.szs']
    donors = (common_parts['cm_UnderBase_00.szs'], menu_parts['mn_CompeInfo_00.szs'])
    return (_patch(menu, KART_LAYOUTS, 'mn_L_CameraMode_00', button, control, back, donors),
            _patch(race, PAUSE_LAYOUTS, 'rc_L_CameraMode_00', button, control, back, donors))
