"""Index the imported game's Super Star voices without changing any game data."""
import os
from pathlib import Path
import struct


STAR_EVENTS = {b'BGM_ITM_STAR_STATE_PL', b'BGM_ITM_STAR_STATE_EN'}
KEY_BYTES = 32  # 16 signed DSP ADPCM predictor coefficients, unchanged by pitch and volume.


def u32(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def channels(data, table, coefficient_ref):
    count = u32(data, table)
    if not 1 <= count <= 32:
        raise ValueError('invalid audio channel count')
    for i in range(count):
        entry = table + u32(data, table + 8 + i*8)
        start = entry + u32(data, entry + coefficient_ref)
        key = data[start:start + KEY_BYTES]
        if len(key) != KEY_BYTES:
            raise ValueError('truncated audio coefficients')
        yield key


def stream_keys(header):
    if header[:6] != b'FSTM\xff\xfe':
        raise ValueError('unknown stream format')
    info = u32(header, 24)
    if header[info:info+4] != b'INFO':
        raise ValueError('missing stream metadata')
    params = info + 8 + u32(header, info + 12)
    if header[params] == 2:
        yield from channels(header, info + 8 + u32(header, info + 28), 4)


def bank_keys(data):
    if data[:4] != b'BARS':
        raise ValueError('unknown sound bank')
    count = u32(data, 12)
    if count > (len(data)-16)//12:
        raise ValueError('truncated bank directory')
    for i in range(count):
        meta, wave = struct.unpack_from('<II', data, 16 + count*4 + i*8)
        if data[wave:wave+4] == b'FSTP':
            continue  # Prefetched blocks for the corresponding course stream.
        if data[wave:wave+4] != b'FWAV' or data[meta:meta+4] != b'AMTA':
            raise ValueError('unknown sound bank entry')
        names = meta + u32(data, meta + 24)
        if data[names:names+4] != b'STRG':
            raise ValueError('missing event name')
        name = data[names+8:data.index(0, names+8)]
        info = wave + u32(data, wave+24)
        if data[info:info+4] != b'INFO':
            raise ValueError('missing wave metadata')
        if data[info+8] == 2:
            for key in channels(data, info+28, 12):
                yield name, key


def prepare(romfs, output):
    music, effects = set(), set()

    def read_error(error):
        raise error

    try:
        for directory, _, names in os.walk(romfs, onerror=read_error):
            for name in names:
                path = Path(directory)/name
                if path.suffix.lower() == '.bfstm':
                    with path.open('rb') as handle:
                        effects.update(stream_keys(handle.read(65536)))
                elif path.suffix.lower() == '.bars':
                    for event, key in bank_keys(path.read_bytes()):
                        (music if event in STAR_EVENTS else effects).add(key)
    except (OSError, ValueError, IndexError, struct.error) as error:
        # An unknown bank could share a key with a sound effect. Keep normal audio.
        print(f'Super Star music mute unavailable for this audio format: {error}', flush=True)
        music.clear()
    index = output/'mk8-star-music.bin'
    pending = index.with_suffix('.bin.pending')
    pending.write_bytes(b'MK8STAR1' + b''.join(sorted(music - effects)))
    os.replace(pending, index)
    return index
