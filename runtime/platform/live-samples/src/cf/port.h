/* DT2 OS1.17 native bindings. Resolved/authenticated by devices/fw and the
 * standard port lockfile; content modules never include this header. */
#ifndef LIVE_PORT_117_H
#define LIVE_PORT_117_H
#include <stdint.h>
void lv_fw_recorder_lock(void) __asm__("cf.recorder.fn.lock");
void lv_fw_recorder_unlock(void) __asm__("cf.recorder.fn.unlock");
const uint8_t *lv_fw_recorder_chunk(uint32_t a0, uint32_t a1,
                                    uint32_t a2) __asm__("cf.recorder.fn.chunk");
void lv_fw_recorder_start(uint32_t a0) __asm__("cf.recorder.fn.start");
void lv_fw_recorder_stop(uint32_t a0) __asm__("cf.recorder.fn.stop");
void lv_fw_recorder_discard(uint32_t a0) __asm__("cf.recorder.fn.discard");
uint32_t lv_fw_recorder_count(uint32_t a0) __asm__("cf.recorder.fn.count");
uint32_t lv_fw_recorder_state(uint32_t a0) __asm__("cf.recorder.fn.state");
uint32_t lv_fw_recorder_controller(void) __asm__("cf.recorder.fn.controller");
uint8_t *lv_fw_malloc(uint32_t a0) __asm__("cf.mem.fn.allocation_wrapper");
void lv_fw_free(void *a0) __asm__("cf.mem.fn.deallocation_wrapper");
void lv_fw_slot_clear(uint32_t a0) __asm__("cf.samples.fn.slot_clear");
uint32_t lv_fw_project_singleton(void) __asm__("cf.project.fn.singleton");
uint32_t lv_fw_project_settings(uint32_t a0) __asm__("cf.project.fn.settings");
uint32_t lv_fw_tempo(void) __asm__("cf.transport.fn.tempo");
uint32_t lv_fw_playing(void) __asm__("cf.transport.fn.playing");
uint32_t lv_fw_brain(void) __asm__("cf.view.fn.brain.instance");
uint32_t lv_fw_preview_start(uint32_t a0,
                             const uint32_t *a1) __asm__("cf.samples.fn.preview_start");
uint32_t lv_fw_preview_stop(void) __asm__("cf.samples.fn.preview_stop");
uint32_t lv_fw_sample_parameter(uint32_t a0, uint32_t a1,
                                uint32_t a2) __asm__("cf.project.fn.sample_parameter");
uint32_t lv_fw_parameter_set(uint32_t a0, uint32_t a1, uint32_t a2, int32_t a3, uint32_t a4,
                             uint32_t a5, uint32_t a6) __asm__("cf.param.fn.set_value");
int32_t lv_fw_sample_page(uint32_t a0, const void *a1,
                          uint32_t a2) __asm__("cf.link.fn.sample_page");
uint32_t lv_fw_rec_source(uint32_t a0) __asm__("cf.recorder.fn.rec_source");
uint32_t lv_fw_rec_channel(uint32_t a0) __asm__("cf.recorder.fn.rec_channel");
uint32_t lv_fw_rec_length(uint32_t a0) __asm__("cf.recorder.fn.rec_length");
uint32_t lv_fw_rec_monitor(uint32_t a0) __asm__("cf.recorder.fn.rec_monitor");
void lv_fw_rec_set_source(uint32_t a0, uint32_t a1) __asm__("cf.recorder.fn.rec_set_source");
void lv_fw_rec_set_channel(uint32_t a0, uint32_t a1) __asm__("cf.recorder.fn.rec_set_channel");
void lv_fw_rec_set_length(uint32_t a0, uint32_t a1) __asm__("cf.recorder.fn.rec_set_length");
void lv_fw_rec_set_monitor(uint32_t a0, uint32_t a1) __asm__("cf.recorder.fn.rec_set_monitor");
extern const uint8_t lv_site_preview_open_return __asm__("cf.samples.site.preview_open_return");
#define LV_SITE_PREVIEW_OPEN_RETURN ((uintptr_t)&lv_site_preview_open_return)
extern const uint8_t
    lv_site_preview_read_initial_return __asm__("cf.samples.site.preview_read_initial_return");
#define LV_SITE_PREVIEW_READ_INITIAL_RETURN ((uintptr_t)&lv_site_preview_read_initial_return)
extern const uint8_t
    lv_site_preview_read_stream_return __asm__("cf.samples.site.preview_read_stream_return");
#define LV_SITE_PREVIEW_READ_STREAM_RETURN ((uintptr_t)&lv_site_preview_read_stream_return)

extern const uint32_t lv_active_pattern_lit __asm__("cf.transport.site.live_active_pattern_lit");
#define LV_ACTIVE_PATTERN                                                                          \
    ((volatile uint32_t *)(uintptr_t)*(const volatile uint32_t *)&lv_active_pattern_lit)
extern const uint32_t lv_sequencer_step_lit __asm__("cf.transport.site.live_sequencer_step_lit");
#define LV_SEQUENCER_STEP                                                                          \
    ((volatile uint16_t *)(uintptr_t)*(const volatile uint32_t *)&lv_sequencer_step_lit)
extern const uint32_t lv_sample_tick_lit __asm__("cf.transport.site.live_sample_tick_lit");
#define LV_SAMPLE_TICK                                                                             \
    ((volatile uint32_t *)(uintptr_t)*(const volatile uint32_t *)&lv_sample_tick_lit)
extern const uint32_t lv_active_kit_lit __asm__("cf.project.site.live_active_kit_lit");
#define LV_ACTIVE_KIT                                                                              \
    ((volatile uint32_t *)(uintptr_t)*(const volatile uint32_t *)&lv_active_kit_lit)
/* DT2 1.17. The native single-word helper stores value << 16 into the
 * smoother state for exactly one track and parameter. */
extern const uint32_t lv_mirror_lit __asm__("cf.param.site.live_mirror_lit");
#define LV_MIRROR ((const volatile uint16_t *)(uintptr_t)lv_mirror_lit)
void lv_fw_set_glide_word(uint32_t track, uint32_t value, uint32_t index)
    __asm__("cf.param.fn.live_set_glide_word");
#endif
