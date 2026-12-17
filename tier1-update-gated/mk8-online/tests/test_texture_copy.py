"""Compare the prepared texture converter with the pinned renderer, including padding and partial GOBs."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'toolchain'))
from native import DEFAULT_COMPILER, cc, compiler_env
from texture_copy import prepare


@unittest.skipUnless(DEFAULT_COMPILER.is_file(), 'Native compiler required')
class TextureCopyTests(unittest.TestCase):
    def test_upload_and_readback_match_pinned_layout(self):
        upstream = ROOT / 'upstream/smm2recomp/recomp/runtime/nvn'
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            nvn = work / 'nvn'
            nvn.mkdir()
            shutil.copyfile(upstream / 'tegra.c', nvn / 'tegra.c')
            prepare(work)
            # Link the baseline and candidate into a single executable so Windows can release it before cleanup.
            driver = work / 'check.c'
            driver.write_text(DRIVER, encoding='utf-8')
            objects = []
            for label, source in [('original', upstream / 'tegra.c'), ('candidate', nvn / 'tegra.c')]:
                obj = work / (label + '.o')
                # Other public helpers are defined by both copies of the same translation unit.
                names = ('default_block_height_log2', 'layout_init', 'level', 'layer_size', 'total_size',
                         'swizzle', 'deswizzle')
                rename = [f'-Dtegra_{name}={label}_{name}' for name in names]
                subprocess.run([*cc(), '-O2', '-I'+str(upstream), *rename, '-c', source, '-o', obj],
                               check=True, env=compiler_env())
                objects.append(obj)
            exe = work / ('check.exe' if sys.platform == 'win32' else 'check')
            subprocess.run([*cc(), driver, *objects, '-o', exe], check=True, env=compiler_env())
            subprocess.run([exe], check=True)


DRIVER = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void Copy(const uint8_t *, uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
extern Copy original_swizzle, candidate_swizzle, original_deswizzle, candidate_deswizzle;

int main(void) {
    const unsigned widths[] = {1, 3, 15, 16, 17, 31, 63, 64, 65, 127, 128, 129};
    for (size_t k = 0; k < sizeof widths / sizeof widths[0]; ++k)
    for (unsigned b = 1; b <= 16; b *= 2)
    for (unsigned bh = 0; bh <= 4; bh += 2)
    for (unsigned bd = 0; bd <= 2; ++bd) {
        unsigned w = widths[k], h = 19, d = 5;
        size_t bytes = (size_t)((w*b+63)/64) * ((h+(8u<<bh)-1)/(8u<<bh))
                     * ((d+(1u<<bd)-1)/(1u<<bd)) * (512u<<(bh+bd)) + 32;
        uint8_t *src = malloc(bytes), *expected = malloc(bytes), *actual = malloc(bytes);
        if (!src || !expected || !actual) return 1;
        for (size_t i = 0; i < bytes; ++i) src[i] = (uint8_t)(i*67 + (i>>7)*31);
        for (int upload = 0; upload <= 1; ++upload) {
            memset(expected, 0xdb, bytes);
            memset(actual, 0xdb, bytes);
            (upload ? original_deswizzle : original_swizzle)(src+3, expected+5, w,h,d,b,bh,bd);
            (upload ? candidate_deswizzle : candidate_swizzle)(src+3, actual+5, w,h,d,b,bh,bd);
            if (memcmp(expected, actual, bytes)) {
                fprintf(stderr, "layout mismatch: width %u, bytes/block %u, tiling %u/%u, upload %d\n",
                        w, b, bh, bd, upload);
                return 2;
            }
        }
        free(src); free(expected); free(actual);
    }
    return 0;
}
'''
