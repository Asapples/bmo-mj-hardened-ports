#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define BCDEC_IMPLEMENTATION
#include "bcdec.h"

/* The verified 4.0.1 title image is exactly 1920 × 1080. */
int main(void) {
    enum { width = 1920, height = 1080 };
    uint32_t rows[4 * width];
    uint64_t block[2];
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    for (int y = 0; y < height; y += 4) {
        for (int x = 0; x < width; x += 4) {
            if (fread(block, sizeof block, 1, stdin) != 1)
                return 1;
            bcdec_bc7(block, rows + x, width * 4);
        }
        if (fwrite(rows, sizeof rows, 1, stdout) != 1)
            return 1;
    }
    return 0;
}
