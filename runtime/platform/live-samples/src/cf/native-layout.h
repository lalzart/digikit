#ifndef LV_NATIVE_LAYOUT_H
#define LV_NATIVE_LAYOUT_H

#include <stdint.h>

/* Digitakt II OS 1.17. Only the native adapter knows these field layouts.
 * The caller validates the owner and zero-based track before reading.
 * Keep loads volatile and separate so a yielding setter can be rechecked. */
static inline const volatile uint8_t *sb_sound(uint32_t kit, uint32_t track)
{
    return (const volatile uint8_t *)(uintptr_t)(kit + 0x450u * track);
}

/* Each argument is evaluated once. Keep the original load expressions
 * here so the ColdFire compiler preserves register allocation in hooks. */
#define LV_SOUND_MACHINE(sound) ((sound)[0xd6])
#define LV_SOUND_SLOT(sound) (*(const volatile uint16_t *)((sound) + 0x80))
#define LV_PATTERN_VELOCITY(pattern, track) \
    (*(const volatile uint8_t *)((pattern) + 0x480u + (track) * 0x6a5u))

/* The SAMP mirror and glide control use the same word index. */
enum { LV_SAMP_WORD = 28u };
#define LV_MIRROR_SLOT(mirror, track) ((mirror)[17u + (track) * 71u + LV_SAMP_WORD])

/* The sequencer frame is indexed in 16-bit words, unlike kit offsets. */
#define LV_FRAME_MACHINE(frame, track) ((frame)[0x4au + (track)])
#define LV_FRAME_SLOT(frame, track) ((frame) + 0x70u + (track) * 0x30u)

enum {
    LV_PROJECT_DATA = 0x10u,
    LV_PROJECT_INDEX = 0x138u,
    LV_PROJECT_KEY_OFFSET = 0x1d2u,
    LV_PATTERN_BASE = 0x1cu,
    ROUTE_PATTERN_STRIDE = 0x1db8cu,
    LV_KIT_BASE = 0xedc61cu,
    ROUTE_KIT_STRIDE = 0x5574u,
};
#define LV_DSP_POOL_BASE 0x8422b9c8u
#define LV_POOL_BYTES 0x18800000u
#endif
