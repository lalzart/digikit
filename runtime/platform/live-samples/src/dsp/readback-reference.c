/* Algorithm reference for readback.s, ported from the lab's own source.
 * Not a build input: assembly uses patchkit relocations for these bindings.
 * No allocation, audio mutation or file I/O. */
#include "readback-reference.h"
typedef unsigned U;
typedef unsigned char B;
#define S ((volatile U *)DSP_STATE)
#define Q ((volatile U *)LP0_REQUEST)

static U valid_header(U slot, U start, U size, U len, U rate, U stereo)
{
    volatile U *p = (volatile U *)(SLOTS + slot * 20u);
    U lo, hi, left, right;
    if (!slot || slot > 1023u || start < 1024u || !size)
        return 0;
    lo = start - 1024u;
    if (lo >= POOL_BYTES || size > POOL_BYTES - lo)
        return 0;
    hi = lo + size;
    left = p[0];
    right = p[1];
    if (!len || (len & 1u) || rate != 48000u || stereo > 1u)
        return 0;
    if (p[2] != len || p[3] != rate || *(volatile B *)(SLOTS + slot * 20u + 16u) != stereo)
        return 0;
    if (left < lo || left >= hi || len > hi - left)
        return 0;
    if (stereo && (right < lo || right >= hi || len > hi - right))
        return 0;
    return 1;
}

/* The two absolute playback pointers alias for mono. Word six is
 * the allocation midpoint offset with its low bit set for mono.
 * Reconstruct the offsets from its allocation and require the DSP's committed
 * descriptor to agree, including after every control gap. No data address is
 * accepted merely because it appears in the request. */
static U valid_pin(const volatile U *q)
{
    U pin = q[14] >> 16, token = q[14] & 0xffffu;
    U start = q[6] - 1024u, size = q[7], len = q[8];
    if (pin >= 16u || !token || token == 0xffffu || q[5] || q[2] != _sb_state[1] ||
        q[6] < 1024u || ((start | size) & 8191u) || start >= POOL_BYTES ||
        size > POOL_BYTES - start || len < 282u || len > READBACK_MAX_CHANNEL_BYTES ||
        (len & 1u) || size < (q[10] ? 2u : 1u) * len + 96u || q[9] != 48000u || q[10] > 1u)
        return 0;
    volatile U *p = _sb_pins + 8u * pin;
    U left = start + 32u, right = left + size / 2u;
    return p[7] == token && p[2] == len / 2u && p[3] == 48000u && p[4] == 1u &&
           p[5] == left && p[6] == (right | !q[10]) && p[0] == (U)WINDOW + left &&
           p[1] == (U)WINDOW + (q[10] ? right : left);
}

void readback_latch(void)
{
    U i, serial = Q[4], pos = Q[11], count = Q[12], len = Q[8], stereo = Q[10];
    U close = Q[1] == 2u;
    U pin = Q[1] == RB_PIN_READ;
    U bad = Q[0] != RB_MAGIC || (!close && !pin && Q[1] != 1u) ||
            Q[13] != ~serial || (!pin && Q[14]) || Q[15] != RB_MARKER;
    U total;
    if (!Q[2] || !serial || serial <= S[4] || S[0] == 0xffffffffu)
        bad = 1;
    if (Q[3] < 0x7ffb0001u || Q[3] > 0x7ffbffffu)
        bad = 1;
    if (close) {
        if (count || pos)
            bad = 1;
    } else {
        if (!count || count > CHUNK || len > READBACK_MAX_CHANNEL_BYTES || stereo > 1u)
            bad = 1;
        total = len;
        if (stereo)
            total = len * 2u;
        if (pos >= total || count > total - pos)
            bad = 1;
        if (pin ? !valid_pin(Q) : !valid_header(Q[5], Q[6], Q[7], len, Q[9], stereo))
            bad = 1;
    }
    if (bad) {
        S[20]++;
        return;
    }
    for (i = 1; i < 16; i++)
        S[i] = Q[i];
    S[16] = 0;
    S[17] = close ? 2u : 0u;
    if (pin) {
        S[24] = S[6] - 1024u + 32u;
        S[25] = S[24] + S[7] / 2u;
    } else if (!close)
        for (i = 0; i < 5; i++)
            S[24 + i] = *(volatile U *)(SLOTS + Q[5] * 20u + i * 4u);
    S[0]++; /* Commit only after the complete immutable request/header. */
}

static void put32(volatile B *p, U offset, U value)
{
    p[(offset + 0u) ^ 1u] = (B)(value >> 24);
    p[(offset + 1u) ^ 1u] = (B)(value >> 16);
    p[(offset + 2u) ^ 1u] = (B)(value >> 8);
    p[(offset + 3u) ^ 1u] = (B)value;
}

/* The actual DSP runs its retirement scan before exposing _ex_wait.
 * Here the caller supplies those eight words, including the scan result. */
static void control(volatile B *out, U replay)
{
    U i;
    if (replay)
        for (i = 0; i < RB_HEADER; ++i)
            out[RB_CONTROL_BYTES + i] = ((volatile B *)&S[32])[i];
    else
        put32(out, RB_CONTROL_BYTES, 0);
    put32(out, 4, _sb_cue_ack);
    put32(out, 8, _ex_live[5]);
    put32(out, 12, _ex_live[6]);
    for (i = 0; i < 4; ++i)
        put32(out, 16 + i * 4, RB_VOICE(i));
    for (i = 0; i < 8; ++i)
        put32(out, 32 + i * 4, _ex_wait[i]);
    for (i = 0; i < 5; ++i)
        put32(out, 64 + i * 4, _sb_state[i]);
    put32(out, 0, RB_CONTROL);
}

void readback_emit(uintptr_t reply)
{
    volatile B *out;
    volatile U *p;
    U rev = S[0], cursor = S[16], count, status = 0, i, b, at, word, channel, frame, h;
    U serial = S[4], epoch = S[2], token = S[3], position = S[11];
    if (reply != ((uintptr_t)&_lv_reply_a) && reply != ((uintptr_t)&_lv_reply_b) &&
        reply != ((uintptr_t)&_lv_reply_a + 0x28000000u) &&
        reply != ((uintptr_t)&_lv_reply_b + 0x28000000u)) {
        _ex_wait[8] = 0;
        return;
    }
    out = (volatile B *)(reply + DK_REPLY_RECORDER);
    put32(out, 0, 0);
    if (!rev || S[21] == rev) {
        control(out, rev != 0);
        return;
    }
    /* Consecutive render observations take precedence over one payload.
     * Neither its cursor nor its schedule advances on this extra reply. */
    if (_ex_wait[8] && _ex_wait[0] != _ex_wait[5]) {
        control(out, 0);
        return;
    }
    S[18] = (S[18] + 1u) & RB_SCHEDULE_MASK;
    if (!S[18]) {
        control(out, 0);
        return;
    }
    /* Explicit negative-control latch; zero in every normal initialized build.
     * Suppress data generation while still permitting the CLOSE fence. */
    if (S[31] && S[1] != 2u)
        return;
    if (S[17] == 2u) {
        status = 2u;
        count = 0;
    } else {
        if (S[1] == RB_PIN_READ) {
            if (!valid_pin(S) || S[24] != S[6] - 1024u + 32u || S[25] != S[24] + S[7] / 2u)
                status = 1;
        } else {
            p = (volatile U *)(SLOTS + S[5] * 20u);
            for (i = 0; i < 5; i++)
                if (p[i] != S[24 + i])
                    status = 1;
            if (!valid_header(S[5], S[6], S[7], S[8], S[9], S[10]))
                status = 1;
        }
        count = S[12] - cursor;
        if (count > RB_PAYLOAD)
            count = RB_PAYLOAD;
        if (status)
            count = 0;
    }
    put32(out, 4, serial);
    put32(out, 8, epoch);
    put32(out, 12, token);
    put32(out, 16, position);
    put32(out, 20, cursor);
    put32(out, 24, count);
    put32(out, 28, status);
    for (i = 0; i < count; i++) {
        at = position + cursor + i;
        word = at >> 1;
        channel = 0;
        frame = word;
        if (S[10]) {
            channel = word & 1u;
            frame = word >> 1;
        }
        b = *(volatile B *)(WINDOW + S[24 + channel] + frame * 2u + ((at & 1u) ^ 1u));
        out[(RB_HEADER + i) ^ 1u] = (B)b;
    }
    h = 2166136261u;
    for (i = 0; i < 32u; i++) {
        b = i < 4u ? (RB_MAGIC >> (24u - i * 8u)) & 255u : out[i ^ 1u];
        h = (h ^ b) * 16777619u;
    }
    for (i = 0; i < count; i++)
        h = (h ^ out[(RB_HEADER + i) ^ 1u]) * 16777619u;
    put32(out, 32, h);
    if (S[0] != rev)
        return;
    put32(out, 0, RB_MAGIC);
    if (status == 2) {
        for (i = 0; i < RB_HEADER; ++i)
            ((volatile B *)&S[32])[i] = out[i];
        S[21] = rev;
    }
    cursor += count;
    if (cursor == S[12])
        cursor = 0;
    S[16] = cursor;
    S[17] = status;
    S[19]++;
}
