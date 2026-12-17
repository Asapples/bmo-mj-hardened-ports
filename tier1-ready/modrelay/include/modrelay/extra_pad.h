#ifndef MODRELAY_EXTRA_PAD_H
#define MODRELAY_EXTRA_PAD_H

/* The 3DS buttons nn::hid does not report: ZL, ZR and the C-stick of a New
 * 3DS (or a Circle Pad Pro), from the ir:rst service. The SDK opens its own
 * session once, as libctru does, and maps its shared memory in the first free
 * page of the shared memory range. Without it (no such service, no free page)
 * these buttons simply read as released.
 *
 * mr_3ds_extra_pad_update, once per game frame, samples the buttons:
 * mr_3ds_extra_pad_held then gives those held, mr_3ds_extra_pad_pressed those
 * that went down since the previous update. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { MR_3DS_ZL = 1u << 14, MR_3DS_ZR = 1u << 15 };

/* The shared memory (word 4: the newest sample; samples of four words from
 * word 6: held, pressed, released, C-stick), or NULL. Opens it on first use. */
const volatile uint32_t *mr_3ds_extra_pad(void);
void mr_3ds_extra_pad_update(void);
uint32_t mr_3ds_extra_pad_held(void);
uint32_t mr_3ds_extra_pad_pressed(void);

#ifdef __cplusplus
}
#endif

#endif
