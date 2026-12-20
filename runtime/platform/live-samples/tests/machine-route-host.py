"""Exercise the real DT2 binding and assignment code with synthetic firmware accessors."""

from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[4]
cf = Path(__file__).resolve().parent.parent / "src/cf"
main = (cf / "main-capture.c").read_text()
code = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "main-capture.h"
#include "sb-machine.h"
struct lv_state live_state;
static uint32_t current_kit = 1u;
static uint32_t sb_closed, masked, fail_slot;
static uint16_t sounds[16][0x450/2];
static uint16_t lengths[16];
#define LV_ACTIVE_KIT (&current_kit)
static uintptr_t current_pattern;
#define LV_ACTIVE_PATTERN (&current_pattern)
static uint16_t mirror[17 + 16 * 71];
#define LV_MIRROR mirror
static uint32_t snaps, expected_track, changes;
static void sb_persist_changed(uint32_t track) {
    assert(track == expected_track && !masked);
    ++changes;
}
static void lv_fw_set_glide_word(uint32_t track, uint32_t value, uint32_t index) {
    assert(masked && track == expected_track && index == 28 && !value);
    assert(!mirror[17 + track*71 + index] && !sounds[track][0x40]);
    ++snaps;
}
static uint8_t *test_sound(uint32_t kit, uint32_t t) {
    assert(kit == current_kit && kit && t < 16);
    return (uint8_t *)sounds[t];
}
#define sb_sound test_sound
static uint32_t dkrt_irq_mask(void) { assert(!masked); return masked = 1; }
static void dkrt_irq_restore(uint32_t v) { assert(v && masked); masked = 0; }
int sb_available(void) { return !sb_closed; }
int32_t lv_reserve_row(uint32_t i) { assert(i < LV_BUFFERS); return 0; }
int32_t lv_validate_take(const struct lv_take *a) { (void)a; return 0; }
static uint32_t project(void) { return 10; }
static uint32_t lv_fw_sample_parameter(uint32_t p, uint32_t code, uint32_t t) {
    assert(p == 10 && t < 16);
    assert(code == 0x16 || code == sb_sample_code(sb_sound(current_kit,t)[0xd6]));
    return t+1;
}
static uint32_t parameter_value(uint32_t object, uint32_t code) {
    return code == 0x16 ? lengths[object-1] : sounds[object-1][0x40];
}
static uint32_t set_track_default(uint32_t object, uint32_t code, uint32_t v) {
    if (code == 0x16) return lengths[object-1] = v;
    if (fail_slot && !v) return 123;
    return sounds[object-1][0x40] = v;
}
"""
code += main[main.index("struct sb_binding") : main.index("struct sb_capture")]
code += main[main.index("void sb_leave_kit(") : main.index("int32_t sb_arm(")]
assignment = (cf / "track-assignment.inc").read_text()
code += assignment[assignment.index("int32_t lv_assign(") :]
code += r"""
int main(void) {
    uint16_t frame[0x401] = {0};
    uint8_t synthetic[0x6a5*16] = {0};
    current_pattern = (uintptr_t)synthetic;
    live_state.epoch = 10;
    for (unsigned j=0; j<LV_BUFFERS; ++j) live_state.live[j]=1;
    for (unsigned j=0; j<LV_SNAPSHOTS; ++j) live_state.snapshots[j].generation=1;
    live_state.takes[0].trig_length=62;
    for (unsigned m=0; m<256; ++m) {
        uint32_t code = !m ? 0xcd : (m==4 && SB_ENABLE_GRID) ? 0xf1 :
                        (m==3 && SB_ENABLE_REPITCH) ? 0xe8 :
                        (m==1 && SB_ENABLE_WERP) ? 0xd6 :
                        (m==2 && SB_ENABLE_STRETCH) ? 0xdf : 0;
        assert(sb_sample_code(m)==code);
        for (unsigned t=0; t<16; ++t) {
            frame[0x4a+t] = sb_sound(current_kit,t)[0xd6] = m;
            sounds[t][0x40] = 77;
            lengths[t] = 17;
            synthetic[0x480+t*0x6a5] = t%2 ? 127 : 90;
            expected_track = t;
            uint32_t previous = snaps, edits = changes;
            fail_slot = 1;
            assert(lv_assign(0,t)==(code ? DK_LIVE_E_LOAD : DK_LIVE_E_FORMAT));
            assert(lengths[t]==17 && sounds[t][0x40]==77);
            assert(snaps == previous && edits == changes);
            fail_slot = 0;
            if (!code) continue;
            assert(lv_assign(t<4?t:4+t,t)==DK_LIVE_OK);
            assert(changes == edits + 1);
            assert(!masked && sounds[t][0x40]==0 && lengths[t]==(m?17:62));
            assert(sb_binding_revision(current_kit,t,0));
            assert(snaps == previous + 1);
            assert(sb_kit.refresh == 3);
            assert(((sb_kit.trim[t/4] >> ((t%4)*8)) & 255u) == (t%2 ? 161u : 0u));
            assert(synthetic[0x480+t*0x6a5] == (t%2 ? 127 : 90));
            synthetic[0x480+t*0x6a5] = 100;
            /* A locked slot can stay nonzero even when the default is OFF. */
            mirror[17 + t*71 + 28] = 19;
            assert(lv_assign(t<4?t:4+t,t)==DK_LIVE_OK);
            assert(snaps == previous + 1 && mirror[17 + t*71 + 28] == 19);
            assert(!((sb_kit.trim[t/4] >> ((t%4)*8)) & 255u));
            mirror[17 + t*71 + 28] = 0;
        }
        if (!code) continue;
        for (unsigned slot=0; slot<1024; ++slot) {
            for (unsigned t=0;t<16;++t) frame[0x70+0x30*t]=slot;
            sb_route(frame);
            for (unsigned t=0;t<16;++t)
                assert(frame[0x70+0x30*t]==(slot?slot:0x401+(t<4?t:4+t)));
        }
        memset(frame,0,sizeof(frame));
        for (unsigned t=0;t<16;++t) frame[0x4a+t]=m?0:4;
        sb_route(frame);
        for (unsigned t=0;t<16;++t) {
            assert(!frame[0x70+0x30*t]);
            frame[0x4a+t]=m;
            sb_sound(current_kit,t)[0xd6]=m?0:4;
            assert(!sb_binding_revision(current_kit,t,0));
        }
        sb_route(frame);
        for (unsigned t=0;t<16;++t) sb_sound(current_kit,t)[0xd6]=m;
        live_state.epoch++; sb_route(frame); live_state.epoch--;
        current_kit++; sb_route(frame); current_kit--;
        sb_closed=1; sb_route(frame); sb_closed=0;
        for (unsigned t=0;t<16;++t) assert(!frame[0x70+0x30*t]);
        expected_track = 0;
        uint32_t stale=sb_binding_revision(current_kit,0,0);
        assert(lv_assign(1,0)==DK_LIVE_OK);
        assert(!sb_unbind_default(current_kit,0,0,stale));
        assert(sb_binding_revision(current_kit,0,0));
        assert(sb_unbind_default(current_kit,0,0,sb_binding_revision(current_kit,0,0)));
        assert(!sb_binding_revision(current_kit,0,0));
        sb_leave_kit(current_kit, live_state.epoch + 1);
        sb_leave_kit(current_kit + 1, live_state.epoch);
        assert(sb_track_binding(15) == LV_BUFFERS + LV_SNAPSHOTS);
        sb_leave_kit(current_kit, live_state.epoch);
        for (unsigned t=0; t<16; ++t)
            assert(!sb_kit.source[t] && !sb_track_binding(t) && !sb_kit.trim[t/4]);
    }
    /* Empty ONESHOT + empty BUF remains assignable and keeps its gate. */
    sb_sound(current_kit,0)[0xd6]=0;
    live_state.live[0]=0;
    sounds[0][0x40]=0;
    lengths[0]=55;
    expected_track=0;
    assert(lv_assign(0,0)==DK_LIVE_OK);
    assert(sb_track_binding(0)==1 && sounds[0][0x40]==0 && lengths[0]==55);
    /* Quick Freeze keeps an edited gate and does not re-select the sample.
       Placing different audio on the same track still sets its normal gate. */
    live_state.live[0]=1;
    fail_slot=1;
    assert(lv_assign(LV_BUFFERS,0)==DK_LIVE_OK);
    assert(sb_track_binding(0)==LV_BUFFERS+1 && lengths[0]==55);
    fail_slot=0;
    assert(lv_assign(0,0)==DK_LIVE_OK);
    lengths[0]=33;
    live_state.snapshots[1].generation=2;
    live_state.takes[1].trig_length=47;
    assert(lv_assign(LV_BUFFERS+1,0)==DK_LIVE_OK && lengths[0]==47);
    if (SB_ENABLE_REPITCH) {
        uint32_t rev = sb_binding_revision(current_kit,0,0);
        sb_sound(current_kit,0)[0xd6]=3;
        assert(!sb_track_binding(0));
        sb_machine_changed(current_kit,0,3,rev);
        assert(sb_track_binding(0)==LV_BUFFERS+2 && lengths[0]==47);
        assert(!sb_unbind_default(current_kit,0,0,rev));
        frame[0x4a]=3;
        frame[0x70]=0;
        sb_route(frame);
        assert(frame[0x70]==0x400+LV_BUFFERS+2);
        rev=sb_binding_revision(current_kit,0,0);
        sounds[0][0x40]=9;
        sb_sound(current_kit,0)[0xd6]=1;
        sb_machine_changed(current_kit,0,1,rev);
        assert(!sb_track_binding(0) && sounds[0][0x40]==9);
    }
    assert(!sb_sample_code(UINT32_MAX));
    return 0;
}
"""
with TemporaryDirectory() as tmp:
    src = Path(tmp) / "route.c"
    exe = Path(tmp) / "route"
    src.write_text(code)
    for flags in (
        [],
        [
            "-DSB_ENABLE_GRID=0",
            "-DSB_ENABLE_REPITCH=0",
            "-DSB_ENABLE_WERP=0",
            "-DSB_ENABLE_STRETCH=0",
        ],
    ):
        run(
            [
                "cc",
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-fsanitize=address,undefined",
                "-fno-sanitize-recover=all",
                "-Isdk/include",
                "-Iruntime/core/include",
                "-I" + str(cf),
                *flags,
                str(src),
                "-o",
                str(exe),
            ],
            check=True,
            cwd=root,
        )
        run([str(exe)], check=True)
        print(
            "OK: 256 machine IDs, 16 tracks, 1024 slots, live/frozen links, selector snap, rollback, locks, stale and OFF",
            flags,
        )
