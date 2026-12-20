// Expanded DT2 profiles only. F1..F16 precede saved descriptors (32 bytes
// each). Each recording identity owns one 12-byte gain, including tails.
// Keep the gain count in sync with dsp-voice and LV_GENERATIONS in live.h.
#ifdef SB_PROJECT_128_TAKES
#define SB_SAVED_ROWS 128
#define SB_PIN_ROWS 144
#define SB_PIN_BYTES 4608
#define SB_LAST_SOURCE 0x494
#define SB_GAIN_ROWS 160
#define SB_GAIN_AFTER 161
#define SB_GAIN_BYTES 1920
#else
#ifdef SB_PROJECT_64_TAKES
#define SB_SAVED_ROWS 64
#define SB_PIN_ROWS 80
#define SB_PIN_BYTES 2560
#define SB_LAST_SOURCE 0x454
#define SB_GAIN_ROWS 96
#define SB_GAIN_AFTER 97
#define SB_GAIN_BYTES 1152
#else
#define SB_SAVED_ROWS 48
#define SB_PIN_ROWS 64
#define SB_PIN_BYTES 2048
#define SB_LAST_SOURCE 0x444
#define SB_GAIN_ROWS 64
#define SB_GAIN_AFTER 65
#define SB_GAIN_BYTES 768
#endif
#endif
