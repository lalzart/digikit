#ifndef SB_PROJECT_GUARD_H
#define SB_PROJECT_GUARD_H
#include <dk/platform/live_samples.h>
#include <dk/platform/tool_view.h>

/* OS 1.17 ProjectManager owns the list including CREATE NEW. Once the OS
 * starts clearing the pool it is too late to wait for an outgoing write.
 * Own both edges of each refused gesture. Never replay it automatically. */
enum { SB_PASS, SB_CONSUME, SB_WAIT, SB_UNSAVED };
struct sb_guard {
    uint32_t held;
};

static inline unsigned sb_guard_bit(uint32_t key)
{
    enum { LEVEL_PUSH = 49 };
    return key == DK_TOOL_YES ? 1u : key == LEVEL_PUSH ? 2u : key == DK_TOOL_RIGHT ? 4u : 0u;
}

static inline unsigned sb_guard_event(struct sb_guard *g, const char *name, uint32_t key,
                                      uint32_t flags, unsigned func, uint32_t phase)
{
    enum { PRESS = 1, REPEAT = 8, RELEASE = 16, HOLD = 32 };
    unsigned bit = sb_guard_bit(key);
    if (!bit)
        return SB_PASS;
    if (g->held & bit) {
        if (flags & RELEASE)
            g->held &= ~bit;
        return SB_CONSUME;
    }
    if (!phase || !name || !(flags & PRESS) || (flags & (RELEASE | REPEAT | HOLD)))
        return SB_PASS;
    static const char manager[] = "ProjectManager";
    for (unsigned i = 0; i < sizeof manager; ++i)
        if (name[i] != manager[i])
            return SB_PASS;

    int failed = phase == DK_LIVE_SAVE_RETRYABLE || phase == DK_LIVE_SAVE_FAILED;
    if (failed && key == DK_TOOL_YES && func)
        return SB_PASS;
    g->held |= bit;
    return failed ? SB_UNSAVED : SB_WAIT;
}
#endif
