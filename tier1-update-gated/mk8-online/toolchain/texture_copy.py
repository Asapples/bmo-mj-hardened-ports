"""Copy complete 64-byte Tegra GOB rows without recalculating each sector's address."""

from pathlib import Path


def prepare(runtime: Path):
    path = runtime / 'nvn/tegra.c'
    source = path.read_text(encoding='utf-8')
    loop = '''            // 16-byte runs are contiguous in both layouts
            for (uint32_t x = 0; x < row_bytes; x += 16) {'''
    if source.count(loop) != 1:
        raise ValueError('Tegra surface copy loop changed upstream')
    fast = '''            uint32_t x = 0;
            for (; row_bytes - x >= 64; x += 64) {
                uint64_t base = gob_offset(x, y, z, width_gobs, bh_log2, bd_log2, blocks_rows);
                // The four consecutive 16-byte sectors of a linear row start at 0, 32, 256, 288 in the GOB.
                for (uint32_t sector = 0; sector < 4; sector++) {
                    uint32_t offset = (sector >> 1) * 256 + (sector & 1) * 32;
                    uint32_t column = x + sector * 16;
                    if (to_linear) memcpy(lin + column, src + base + offset, 16);
                    else memcpy(dst + base + offset, lin_src + column, 16);
                }
            }
            for (; x < row_bytes; x += 16) {'''
    path.write_text(source.replace(loop, fast), encoding='utf-8')
