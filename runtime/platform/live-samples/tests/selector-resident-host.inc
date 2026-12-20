/* The native selector still sees ranks 0..127. Exercise all positions
 * through the same window, row formatter and YES release as the device. */
static void saved_window(void)
{
    setup();
    context.saved = 0;
    for (unsigned i = 0; i < LV_SRC_FROZEN; ++i)
        track.frozen[i] = i + 1;
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
        saved_tokens[i] = 1000 + i;
    track.current = (struct lv_src_choice){0, 148, 1127};
    char label[LV_SRC_LABEL], expected[LV_SRC_LABEL];
    assert(page_off_label(view, label) && !strcmp(label, "000 OFF < S128 *"));
    assert(key(LEFT, PRESS) && count == 128 && highlight == 127 && page.first == 20);
    assert(!label_reads); /* Opening the page does not format 128 file names. */
    page_label(highlight, label);
    assert(!strcmp(label, "H16-B4-1234007F *"));
    assert(key(UP, PRESS));
    page_label(highlight, label);
    assert(!strcmp(label, "H15-B3-1234007E"));
    page_label(highlight + 1, label);
    assert(!strcmp(label, "H16-B4-1234007F *"));
    assert(key(DOWN, PRESS) && key(YES, PRESS) && key(YES, RELEASE));
    assert(placed == 1 && !linked && !ordinary && !live_selector.error);
    assert(!key(YES, RELEASE) && placed == 1);

    assert(key(LEFT, PRESS));
    page_move(view, INT32_MIN);
    assert(!highlight && !page.first);
    for (unsigned row = 0; row < 148; ++row) {
        if (row)
            assert(key(DOWN, REPEAT));
        assert(count == 128 && highlight < count && page.first + highlight == row);
        page_label(highlight, label);
        if (row < 4)
            snprintf(expected, sizeof expected, "BUF %u %s", row + 1,
                     live_state.live[row] ? "READY" : "EMPTY");
        else if (row < 20)
            snprintf(expected, sizeof expected, "F%u FROZEN", row - 3);
        else {
            unsigned i = row - 20;
            snprintf(expected, sizeof expected, "%c%02u-B%u-%08X%s", 'A' + (int)(i / 16),
                     i % 16 + 1, i % 4 + 1, 0x12340000u + i, row == 147 ? " *" : "");
        }
        assert(!strcmp(label, expected));
    }
    page_label(UINT32_MAX, label);
    assert(!label[0]);
    for (unsigned i = 147; i; --i) {
        assert(key(UP, REPEAT));
        assert(page.first + highlight == i - 1 && count == 128);
    }
    page_move(view, INT32_MAX);
    assert(highlight == 127 && page.first == 20);
    assert(key(RIGHT, PRESS) && !on_page(view) && !highlight && count == 128);
    assert(!linked && !ordinary);
}

static void saved_identity(void)
{
    setup();
    context.saved = 0;
    track.current = (struct lv_src_choice){0};
    saved_tokens[3] = 12;
    saved_tokens[127] = 0xfffe;
    assert(key(LEFT, PRESS) && count == 6);
    page_move(view, INT32_MAX);
    assert(highlight == 5 && key(YES, PRESS));
    saved_tokens[0] = 6; /* A new earlier row must not redirect this release. */
    assert(key(YES, RELEASE) && placed == 1 && linked == 1 && !ordinary);
    assert(committed.binding == 148 && committed.token == 0xfffe && !committed.slot);
    assert(key(LEFT, PRESS) && count == 7);
    page_move(view, INT32_MAX);
    assert(key(YES, PRESS));
    saved_tokens[127] = 77;
    char label[LV_SRC_LABEL];
    page_label(highlight, label);
    assert(!strcmp(label, "S128 CHANGED"));
    assert(key(YES, RELEASE) && placed == 1 && linked == 1);
    assert(key(LEFT, PRESS));
    page_move(view, INT32_MAX);
    swapped = 1; /* A second check is needed after native rollback yields. */
    assert(key(YES, PRESS) && key(YES, RELEASE) && placed == 2 && linked == 1);
    assert(live_selector.error == DK_LIVE_E_STALE);
    swapped = 0;
    track.frozen[15] = 921;
    track.current = (struct lv_src_choice){0, 20, 921};
    assert(key(LEFT, PRESS) && highlight == 4);
    assert(key(YES, PRESS) && key(YES, RELEASE) && !ordinary && linked == 1);
    assert(!live_selector.error);
}

static void saved_werp(void)
{
    setup();
    context.saved = 0;
    track.current = (struct lv_src_choice){0};
    track.machine = 1;
    saved_tokens[127] = 42;
    assert(key(LEFT, PRESS) && count == 5 && !highlight);
    page_move(view, INT32_MAX);
    assert(highlight == 4);
    char label[LV_SRC_LABEL];
    page_label(4, label);
    assert(!strcmp(label, "H16-B4-1234007F"));
    page_label(5, label);
    assert(!label[0]);
    assert(key(YES, PRESS) && key(YES, RELEASE) && linked == 1 && !ordinary);
    assert(committed.binding == 148 && committed.token == 42);
    track.current = committed;
    assert(key(LEFT, PRESS) && key(YES, PRESS));
    ++live_state.epoch;
    ++track.epoch;
    page_label(4, label);
    assert(!label[0]);
    assert(key(YES, RELEASE) && linked == 1 && !on_page(view));
}

static void saved_handoff(void)
{
    setup();
    context.saved = 0;
    track.current = (struct lv_src_choice){0};
    track.frozen[15] = 921;
    live_state.snapshots[15].generation = LV_GENERATIONS; /* Independent of the project row. */
    assert(key(LEFT, PRESS) && count == 5);
    page_move(view, INT32_MAX);
    assert(key(YES, PRESS));
    saved_tokens[127] = 921;
    live_state.project_row[LV_GENERATIONS - 1u] = 128;
    char label[LV_SRC_LABEL];
    page_label(highlight, label);
    assert(!strcmp(label, "F16 CHANGED"));
    assert(key(YES, RELEASE) && !placed && !linked && !ordinary);
    assert(key(LEFT, PRESS) && count == 5);
    page_move(view, INT32_MAX);
    page_label(highlight, label);
    assert(!strcmp(label, "H16-B4-1234007F"));
    assert(key(YES, PRESS) && key(YES, RELEASE) && linked == 1 && !ordinary);
    assert(committed.binding == 148 && committed.token == 921);

    /* An explicit F route is distinct and must remain selectable. */
    held = 1u << 15;
    track.current = (struct lv_src_choice){0, 20, 921};
    assert(key(LEFT, PRESS) && count == 6 && highlight == 4);
    page_label(4, label);
    assert(!strcmp(label, "H16-B4-1234ABCD *"));
    assert(key(YES, PRESS) && key(YES, RELEASE) && linked == 1 && !ordinary);
    assert(!masked && !live_selector.error);
}
