/* Real controller, fake public services: user gestures and async identities.
 * These tests establish module policy, never native timing or reader drain. */
#include "../src/panel.c"
#include <assert.h>
#include <string.h>

static dk_live_status_info state = {.epoch = 1};
static dk_live_reference_info rows[SKETCHBOOK_ROWS];
static uint32_t session_revision = 1, save_reads;
static uint32_t native_pattern_steps = 128, provider_caps, binding;
static uint32_t kit_bindings[16], kit_reads, invalidations;
static int32_t kit_error = DK_LIVE_E_ARGUMENT;
static dk_live_context_info ctx = {
    .epoch = 1, .tempo_milli_bpm = 120000, .selected_track = 6};
static const dk_tool_view_desc_v1 *registered;
static dk_tool_name_fn *accept_name;
static void *name_arg;
static uint32_t opened, focused, shows, closes, records, finishes, cancels,
    freezes, assigns, names, exports, stops;
static uint32_t freeze_source, recorded_ref, assigned_ref, assigned_track, exported_token,
    exported_epoch;
static dk_live_config captured;
static uint32_t captured_step, gate_reason, key_hits;
static int32_t freeze_result = 11, export_result = 1, assign_result;
static uint32_t placements, saved_phase = DK_LIVE_SAVE_READY;
static uint32_t saved_tracks, skipped, retries;
static int32_t save_error;
#if SKETCHBOOK_RESTORE_TRIAL
static uint32_t releases, released, reclaims, protected_ref;
#endif
static char initial_name[64], export_path[64];
static int32_t row_error;
static char toast[DK_UI_TOAST + 1];
static uint32_t sample_light, linked_lights, target_lights, old_view;
static uint32_t supported = 0xffffu;
static dk_live_meter meter;
static void show_lights(dk_tool_view *v, uint32_t sample, uint32_t linked, uint32_t targets) {
  assert(v == (dk_tool_view *)1);
  sample_light = sample;
  linked_lights = linked;
  target_lights = targets;
}

int32_t dk_ui_toast(dk_ui *ui, const char *text) {
  assert(ui == (dk_ui *)3 && strlen(text) <= DK_UI_TOAST);
  strcpy(toast, text);
  return 0;
}

int32_t dk_tool_view_v1_open(dk_module_ctx *c, const void *d, uint32_t size,
                             dk_tool_view **out) {
  (void)c;
  if (size == sizeof(dk_tool_lit_view_v1)) {
    if (old_view)
      return DK_E_CONTRACT;
    *(((const dk_tool_lit_view_v1 *)d)->writer) = show_lights;
  } else
    assert(old_view && size == sizeof(*registered));
  registered = d;
  *out = (dk_tool_view *)1;
  return 0;
}
int32_t dk_tool_view_v1_show(dk_tool_view *v) {
  (void)v;
  opened = focused = 1;
  ++shows;
  return 0;
}
void dk_tool_view_v1_close(dk_tool_view *v) {
  (void)v;
  if (opened) {
    opened = focused = 0;
    ++closes;
    registered->closed(0);
  }
}
uint32_t dk_tool_view_v1_is_open(dk_tool_view *v) {
  (void)v;
  return opened;
}
uint32_t dk_tool_view_v1_is_active(dk_tool_view *v) {
  (void)v;
  return focused;
}
void dk_tool_view_v1_invalidate(dk_tool_view *v) {
  (void)v;
  ++invalidations;
}
int32_t dk_tool_view_v1_name(dk_tool_view *v, const char *title,
                             const char *initial, uint32_t limit,
                             dk_tool_name_fn *done, void *arg) {
  (void)v;
  assert(!strcmp(title, "Save to +Drive") && limit == 52);
  ++names;
  accept_name = done;
  name_arg = arg;
  strcpy(initial_name, initial);
  return 0;
}
int32_t dk_live_v1_status(dk_live_samples *s, void *out, uint32_t size) {
  (void)s;
  assert(size == sizeof(state));
  memcpy(out, &state, size);
  return 0;
}
int32_t dk_live_v1_context(dk_live_samples *s, void *out, uint32_t size) {
  (void)s;
  if (size == sizeof(dk_live_record_state)) {
    ((dk_live_record_state *)out)->waiting = gate_reason;
    return 0;
  }
  if (size == sizeof(dk_live_session_context)) {
    dk_live_session_context *session = out;
    ++save_reads;
    session->revision = session_revision;
    dk_live_save_context *save = &session->save;
    save->phase = saved_phase;
    save->frames = skipped;
    save->error = save_error;
    save->tracks = saved_tracks;
    save->track.pattern.context = ctx;
    save->track.selected_binding = binding;
    return 0;
  }
  if (size == sizeof(dk_live_meter)) {
    if (!meter.operation)
      return DK_LIVE_E_ARGUMENT;
    *(dk_live_meter *)out = meter;
    return 0;
  }
  if (size == sizeof(dk_live_destinations))
    ((dk_live_destinations *)out)->supported = supported;
  if (size == sizeof(dk_live_kit_context) || size == sizeof(dk_live_destinations)) {
    ++kit_reads;
    if (kit_error)
      return kit_error;
    dk_live_kit_context *kit = out;
    kit->track.pattern.context = ctx;
    kit->track.pattern.pattern_steps = native_pattern_steps;
    kit->track.selected_binding = kit_bindings[ctx.selected_track];
    memcpy(kit->bindings, kit_bindings, sizeof kit_bindings);
    return 0;
  }
  if (size == sizeof(dk_live_track_context)) {
    dk_live_track_context *t = out;
    t->pattern.context = ctx;
    t->pattern.pattern_steps = native_pattern_steps;
    t->selected_binding = binding;
    return 0;
  }
  assert(size == sizeof(ctx) ||
         (size == sizeof(dk_live_pattern_context) && (provider_caps & DK_LIVE_CAP_LONG_STEP)));
  memcpy(out, &ctx, sizeof ctx);
  if (size == sizeof(dk_live_pattern_context))
    ((dk_live_pattern_context *)out)->pattern_steps = native_pattern_steps;
  return 0;
}
int32_t dk_live_v1_reference(dk_live_samples *s, uint32_t kind, uint32_t index,
                             void *out, uint32_t size) {
  (void)s;
  assert(size == sizeof(rows[0]) && kind <= 1 &&
         index < (kind ? SKETCHBOOK_FROZEN : SKETCHBOOK_LIVE));
  uint32_t i = kind ? SKETCHBOOK_LIVE + index : index;
  if (i == 4 && row_error)
    return row_error;
  if (kind && !rows[i].token)
    return DK_LIVE_E_EMPTY;
  memcpy(out, &rows[i], size);
  return 0;
}
int32_t dk_live_v1_info(dk_live_samples *s, uint32_t ref, void *out,
                        uint32_t size) {
  (void)s;
  assert(size == sizeof(dk_live_take_info));
  for (uint32_t i = 0; i < SKETCHBOOK_ROWS; ++i)
    if (rows[i].reference == ref && rows[i].token) {
      dk_live_take_info t = {.token = rows[i].token, .epoch = rows[i].epoch};
      memcpy(out, &t, size);
      return 0;
    }
  return DK_LIVE_E_EMPTY;
}
int32_t dk_live_v1_choice(dk_live_samples *s, uint32_t kind, uint32_t index,
                          char *out, uint32_t size) {
  (void)s;
  (void)index;
  dk_text_copy(out, size, kind ? "L+R" : "MAIN");
  return 0;
}
int32_t dk_live_v1_record(dk_live_samples *s, uint32_t ref, const void *cfg,
                          uint32_t size) {
  (void)s;
  if (size == sizeof(dk_live_key_press)) {
    const dk_live_key_press *hit = cfg;
    assert(hit->epoch == state.epoch && hit->operation == state.operation);
    assert(state.phase == DK_LIVE_ARMED && ref == recorded_ref);
    state.phase = DK_LIVE_RECORDING;
    ++key_hits;
    return 0;
  }
  assert(size == sizeof(captured) || size == sizeof(dk_live_step_config));
  memcpy(&captured, cfg, sizeof captured);
  captured_step = size == sizeof(dk_live_step_config) ? ((const dk_live_step_config *)cfg)->step : 0;
  recorded_ref = ref;
  ++records;
  state.phase = DK_LIVE_ARMED;
  return ++state.operation;
}
int32_t dk_live_v1_finish(dk_live_samples *s) {
  (void)s;
  ++finishes;
  return 0;
}
int32_t dk_live_v1_cancel(dk_live_samples *s) {
  (void)s;
  ++cancels;
  return 0;
}
int32_t dk_live_v1_freeze(dk_live_samples *s, uint32_t ref) {
  (void)s;
  freeze_source = ref;
  ++freezes;
  return freeze_result;
}
int32_t dk_live_v1_assign(dk_live_samples *s, uint32_t ref, uint32_t track) {
  (void)s;
#if SKETCHBOOK_RESTORE_TRIAL
  if (track == DK_LIVE_RELEASE_RAM) {
    assert(ref & DK_LIVE_FROZEN);
    released = ref;
    ++releases;
    return assign_result;
  }
  if (track == DK_LIVE_RECLAIM_RAM) {
    protected_ref = ref;
    ++reclaims;
    return assign_result;
  }
#endif
  if (track == DK_LIVE_RETRY_SAVE) {
    assert(!ref && saved_phase == DK_LIVE_SAVE_RETRYABLE);
    ++retries;
    if (!assign_result)
      saved_phase = DK_LIVE_SAVING;
    return assign_result;
  }
  ++assigns;
  assigned_ref = ref;
  if (!assign_result && (track & DK_LIVE_KEEP_TRACK)) {
    assert(ref & DK_LIVE_FROZEN);
    ++placements;
  }
  assigned_track = track & ~DK_LIVE_KEEP_TRACK;
  return assign_result;
}
int32_t dk_live_v1_export_take(dk_live_samples *s, uint32_t token,
                               uint32_t epoch, const char *path) {
  (void)s;
  ++exports;
  exported_token = token;
  exported_epoch = epoch;
  strcpy(export_path, path);
  return export_result;
}
int32_t dk_live_v1_export_cancel(dk_live_samples *s) {
  (void)s;
  return 0;
}
static unsigned audition_ref;
int32_t dk_live_v1_preview(dk_live_samples *s, uint32_t ref) {
  (void)s;
  audition_ref = ref;
  return 0;
}
int32_t dk_live_v1_preview_stop(dk_live_samples *s) {
  (void)s;
  ++stops;
  return 0;
}

static int send(uint32_t scope, uint32_t k, uint32_t flags, uint32_t mods) {
  dk_tool_event_v1 e = {DK_TOOL_KEY, scope, k, flags, mods, focused, 0};
  return registered->event(0, &e);
}
static void press(uint32_t k, uint32_t mods) {
  if (!send(DK_TOOL_BACKGROUND, k, DK_TOOL_DOWN, mods))
    send(focused ? DK_TOOL_FOCUSED : DK_TOOL_MAIN, k, DK_TOOL_DOWN, mods);
}
static void release(uint32_t k, uint32_t mods) {
  if (!send(DK_TOOL_BACKGROUND, k, 0, mods))
    send(focused ? DK_TOOL_FOCUSED : DK_TOOL_MAIN, k, 0, mods);
}
static void tap_key(uint32_t k, uint32_t mods) {
  press(k, mods);
  release(k, mods);
}
static void quick_chord(int trk_first_up) {
  press(DK_TOOL_TRACK, 0);
  press(DK_TOOL_SONG, 0);
  if (trk_first_up)
    release(DK_TOOL_TRACK, 0);
  release(DK_TOOL_SONG, 0);
  if (!trk_first_up)
    release(DK_TOOL_TRACK, 0);
}
static void acknowledge(uint32_t token) {
  state.operation = freeze_result;
  state.phase = DK_LIVE_IDLE;
  state.result = DK_LIVE_DONE;
  state.completed_ref = DK_LIVE_FROZEN | token;
  sketch_panel_tick(&state);
}
static void turn_with_mods(uint32_t encoder, int32_t delta, uint32_t mods) {
  dk_tool_event_v1 e = {
      DK_TOOL_ENCODER, DK_TOOL_FOCUSED, encoder, 0, mods, 1, delta};
  registered->event(0, &e);
}
static void turn(uint32_t encoder, int32_t delta) {
  turn_with_mods(encoder, delta, 0);
}
static char title[64], footer[64], status_text[64], book_rows[5][64];
static char action_hint[16], key_hint_text[16], panel_links[32];
static void drawn(int32_t x, int32_t y, uint32_t font, const char *text) {
  (void)font;
  assert(strlen(text) < 64);
  if (y == 56 || (y == 55 && x == 69)) strcpy(title, text);
  if (sketch_panel.mode == PANEL) {
    assert(strcmp(text, "STORE") && strcmp(text, "RAM"));
    if (y == 55 && x > 90) strcpy(status_text, text);
    if (x == 16 && y == 22) strcpy(action_hint, text);
    if (x == 16 && (y == 12 || y == 15 || y == 9)) strcat(key_hint_text, text);
    if ((x == 96 || x == 112) && y == 20) strcpy(panel_links, text);
  }
  if (y == 1) strcpy(footer, text);
  if (sketch_panel.mode == BOOK && y >= 12 && y <= 44)
    strcpy(book_rows[(44 - y) / 8], text);
}
static uint32_t progress_width, inverted, map_bits;
static void filled(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) {
  assert(a >= 0 && c >= a && c < 128 && b >= 0 && d >= b && d < 64);
  if (b == 49 && d == 50 && a == 0 && e == -1)
    progress_width = c + 1;
  if (b == 8 && d == 20 && e == -1)
    inverted = 1;
  if (sketch_panel.mode == ASSIGN && (b == 34 || b == 16) && e == -1)
    map_bits |= 1u << (a / 16 + (b == 16 ? 8 : 0));
}
static void redraw(void) {
  const dk_tool_canvas_v1 canvas = {128, 64, drawn, filled};
  title[0] = footer[0] = status_text[0] = 0;
  action_hint[0] = key_hint_text[0] = panel_links[0] = 0;
  progress_width = inverted = map_bits = 0;
  registered->draw(0, &canvas);
}
static void save_gesture(void) {
  sketch_panel.mode = ACTIONS;
  sketch_panel.row = 0;
  sketch_panel.action = 0;
  press(DK_TOOL_YES, 0);
  assert(!names);
  release(DK_TOOL_YES, 0);
  assert(names == 1);
}
#if SKETCHBOOK_RESTORE_TRIAL
static void ticks(unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    sketch_panel_tick(&state);
}
static void view_f1(void) {
  kit_error = 0;
  rows[4] = (dk_live_reference_info){DK_LIVE_FROZEN | 17, 2, 17, 1};
  rows[11] = (dk_live_reference_info){DK_LIVE_FROZEN | 23, 3, 23, 1};
  sketch_panel_show();
  tap_key(DK_TOOL_DOWN_KEY, 0);
  tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
  assert(!ram.ref && !releases); /* A BUF cannot be released. */
  for (unsigned i = 0; i < 4; ++i)
    tap_key(DK_TOOL_DOWN_KEY, 0);
  redraw();
  assert(strstr(title, "2/16") && strstr(footer, "FUNC+LEFT"));
}
#endif
int main(int argc, char **argv) {
  assert(argc == 2);
  uint32_t refs[] = {1, 2, 3, 4};
  for (uint32_t i = 0; i < 4; ++i)
    rows[i] = (dk_live_reference_info){i + 1, i, i + 7, 1};
  const char *test = argv[1];
  uint32_t caps = strcmp(test, "legacy-caps") ? DK_LIVE_CAP_STEP : 0;
  if (!strcmp(test, "long-step"))
    caps |= DK_LIVE_CAP_LONG_STEP;
  if (strncmp(test, "ram-", 4))
    caps |= DK_LIVE_CAP_PREVIEW | DK_LIVE_CAP_EXPORT;
  if (!strcmp(test, "ram-clean") || !strcmp(test, "ram-retry") || !strcmp(test, "ram-f16"))
    caps |= DK_LIVE_CAP_CLEAN;
  if (!strcmp(test, "ram-input") || !strcmp(test, "ram-hints"))
    caps |= DK_LIVE_CAP_KEY | DK_LIVE_CAP_TRACK_INPUT | DK_LIVE_CAP_LONG_STEP;
  if (!strcmp(test, "ram-external"))
    caps |= DK_LIVE_CAP_TRACK_INPUT | DK_LIVE_CAP_EXT_INPUT | DK_LIVE_CAP_KEY;
  provider_caps = caps;
  old_view = !strcmp(test, "legacy-caps");
  assert(sketch_panel_init((dk_module_ctx *)1, (dk_ui *)3, (dk_live_samples *)2, refs, caps) ==
         0);
  sketch_panel_tick(&state);
  if (!strcmp(test, "ram-hints")) {
    kit_error = 0;
    kit_bindings[9] = kit_bindings[15] = 1;
    rows[0].token = 0;
    sketch_panel_show();
    turn(5, 1);
    redraw();
    assert(!strcmp(action_hint, "REC") && !strcmp(key_hint_text, "FUNC+SONG"));
    assert(!strcmp(panel_links, "T10 T16"));
    turn(4, 1);
    assert(!sketch_panel.preferences[0].monitor && !records);
    turn(5, 1);
    redraw();
    assert(!strcmp(action_hint, "ARM") && !strcmp(panel_links, "2"));
    state.phase = DK_LIVE_ARMED;
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(action_hint, "CANCEL") && !strcmp(key_hint_text, "NO"));
    state.phase = DK_LIVE_IDLE;
    gate_reason = DK_LIVE_WAIT_SAMPLES;
    sketch_panel_tick(&state);
    redraw();
    assert(!action_hint[0] && !key_hint_text[0] && strstr(footer, "LOADING"));
    assert(!assigns && !records && !freezes);
    return 0;
  }
  if (!strcmp(test, "ram-external")) {
    sketch_panel_show();
    turn(1, -1);
    turn(1, -1);
    assert(sketch_panel.preferences[0].source == DK_LIVE_SOURCE_EXT);
    turn(1, 1);
    assert(sketch_panel.preferences[0].source == SKETCHBOOK_SOURCE_MAIN);
    turn(1, 1);
    assert(sketch_panel.preferences[0].source == 1);
    turn(1, -1);
    turn(1, -1);
    turn(0, 1);
    assert(sketch_panel.preferences[1].source == SKETCHBOOK_SOURCE_MAIN);
    turn(0, -1);
    turn(5, 1);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(records == 1 && recorded_ref == 1 && captured.source == DK_LIVE_SOURCE_EXT);
    assert(captured.channel == 3 && captured.start == DK_LIVE_START_NOW && !captured.monitor);
    return 0;
  }
  if (!strcmp(test, "ram-input")) {
    sketch_panel_show();
    for (unsigned i = 0; i < 4; ++i)
      assert(!sketch_panel.preferences[i].source && sketch_panel.preferences[i].channel == 3);
    turn(1, -1); /* A track-only provider still stops at MAIN. */
    assert(sketch_panel.preferences[0].source == SKETCHBOOK_SOURCE_MAIN);
    gate_reason = DK_LIVE_WAIT_PROJECT;
    sketch_panel_tick(&state);
    redraw();
    assert(strstr(footer, "LOADING PROJECT") && !strcmp(status_text, "WAIT"));
#if SKETCHBOOK_RESTORE_TRIAL
    saved_phase = DK_LIVE_SAVE_RAM_ONLY;
    sketch_panel_tick(&state);
    redraw();
    assert(strstr(footer, "SAVE PROJECT AS"));
    saved_phase = DK_LIVE_SAVE_READY;
#endif
    gate_reason = DK_LIVE_WAIT_SAMPLES;
    sketch_panel_tick(&state);
    redraw();
    assert(strstr(footer, "LOADING SAMPLES"));
    sketch_panel.error = DK_LIVE_E_RESERVED;
    gate_reason = 0;
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(status_text, "READY") && !records && !sketch_panel.error);
    for (unsigned i = 0; i < 18; ++i) turn(1, 1);
    assert(sketch_panel.preferences[0].source == 16 && !sketch_panel.preferences[1].source);
    turn(2, -1); turn(2, -1); turn(2, -1);
    turn(5, 1); turn(5, 1); turn(5, 1);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(captured.source == 16 && captured.channel == 0 && captured.start == DK_LIVE_START_KEY);
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(action_hint, "PLAY") && !strcmp(key_hint_text, "TRIG"));
    assert(strstr(footer, "NO:CANCEL") && !key_hits);
    assert(!send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_FIRST, DK_TOOL_DOWN | DK_TOOL_REPEAT, 0));
    press(DK_TOOL_TRACK, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    release(DK_TOOL_TRACK, 0);
    tap_key(DK_TOOL_TRIG_FIRST, DK_TOOL_FUNC);
    assert(!key_hits && focused && !closes);
    /* A tick from before the arm and the short wait for DSP start must
     * not let the first note or a following note drop the view. */
    dk_live_status_info armed = state, stale = state;
    --stale.operation;
    stale.phase = DK_LIVE_IDLE;
    sketch_panel_tick(&stale);
    assert(!send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_LAST, DK_TOOL_DOWN, 0));
    assert(!send(DK_TOOL_FOCUSED, DK_TOOL_TRIG_LAST, DK_TOOL_DOWN, 0));
    assert(!send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_LAST, 0, 0));
    assert(!send(DK_TOOL_FOCUSED, DK_TOOL_TRIG_LAST, 0, 0));
    sketch_panel_tick(&armed);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    sketch_panel_tick(&state);
    assert(key_hits == 1 && records == 1 && focused && !closes);
    assert(sample_light == DK_TOOL_SAMPLE_REC);
    tap_key(DK_TOOL_TRIG_FIRST + 3, 0);
    assert(focused && !closes && key_hits == 1);
    state.phase = DK_LIVE_IDLE;
    sketch_panel_tick(&state);
    assert(focused && !closes);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(!opened && closes == 1 && key_hits == 1);
    sketch_panel_show();
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    tap_key(DK_TOOL_NO, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(!opened && cancels == 1 && key_hits == 1);
    state.phase = DK_LIVE_IDLE;
    sketch_panel_show();
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(focused && cancels == 2);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(!opened && key_hits == 1);
    state.phase = DK_LIVE_IDLE;
    sketch_panel_show();
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    tap_key(DK_TOOL_STOP, 0);
    assert(focused && key_hits == 2 && cancels == 3);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(!opened && key_hits == 2);
    state.phase = DK_LIVE_IDLE;
    sketch_panel_show();
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    tap_key(DK_TOOL_SRC, 0);
    assert(!opened);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(!opened && key_hits == 3);
    return 0;
  }
  if (!strcmp(test, "ram-indicators")) {
    sketch_panel_show();
    kit_error = 0;
    kit_bindings[0] = kit_bindings[15] = 1;
    kit_bindings[8] = 2;
    supported = 0xfffbu;
#if SKETCHBOOK_RESTORE_TRIAL
    saved_phase = DK_LIVE_RESTORING;
    tap_key(DK_TOOL_YES, 0);
    redraw();
    assert(!target_lights && !linked_lights && !assigns && strstr(footer, "RESTORING TAKES"));
    saved_phase = DK_LIVE_SAVE_READY;
#endif
    tap_key(DK_TOOL_YES, 0);
    redraw();
    assert(target_lights == supported && linked_lights == 0x8001u && map_bits == linked_lights);
    kit_error = DK_LIVE_E_CONTEXT;
    sketch_panel_tick(&state);
    redraw();
    assert(!map_bits && !linked_lights && !target_lights);
    kit_error = 0;
    sketch_panel_tick(&state);
    assert(linked_lights == 0x8001u);
    focused = 0;
    sketch_panel_tick(&state);
    assert(!linked_lights && !target_lights);
    focused = 1;
    tap_key(DK_TOOL_NO, 0);
    assert(!linked_lights && !target_lights && !assigns);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    meter.operation = state.operation;
    meter.pattern.context = ctx;
    meter.remaining_steps = 3;
    turn(0, 1);
    sketch_panel_tick(&state);
    redraw();
    assert(sample_light == DK_TOOL_SAMPLE_ARM && strstr(footer, "BUF 1  IN 3 STEPS"));
    state.phase = DK_LIVE_RECORDING;
    meter.recorded = 1500;
    meter.total = 6000;
    sketch_panel_tick(&state);
    redraw();
    assert(sample_light == DK_TOOL_SAMPLE_REC && inverted && progress_width == 32);
    assert(!strcmp(action_hint, "END") && !strcmp(key_hint_text, "FUNC+SONG"));
    meter.recorded = meter.total;
    sketch_panel_tick(&state);
    redraw();
    assert(progress_width == 128);
    ++meter.operation;
    sketch_panel_tick(&state);
    redraw();
    assert(!progress_width);
    state.phase = DK_LIVE_DRAINING;
    sketch_panel_tick(&state);
    redraw();
    assert(!sample_light && !inverted);
    state.phase = DK_LIVE_IDLE;
    sketch_panel_tick(&state);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    for (int i = 0; i < 3; ++i)
      tap_key(DK_TOOL_DOWN_KEY, 0);
    rows[4] = (dk_live_reference_info){DK_LIVE_FROZEN | 7, 0, 7, 1};
    kit_bindings[2] = kit_bindings[3] = 5;
    tap_key(DK_TOOL_YES, 0);
    assert(linked_lights == 8 && target_lights == supported);
    rows[4].reference = DK_LIVE_FROZEN | 44;
    sketch_panel_tick(&state);
    assert(!linked_lights && !target_lights && !assigns);
    return 0;
  }
#if SKETCHBOOK_RESTORE_TRIAL
  if (!strcmp(test, "ram-release-f16")) {
    kit_error = 0;
    for (unsigned i = SKETCHBOOK_LIVE; i < SKETCHBOOK_ROWS; ++i) {
      uint32_t token = 100 + i;
      rows[i] = (dk_live_reference_info){DK_LIVE_FROZEN | token, 3, token, 1};
    }
    sketch_panel_show();
    tap_key(DK_TOOL_DOWN_KEY, 0);
    for (unsigned i = 0; i < 22; ++i)
      turn(0, 1);
    redraw();
    assert(strstr(title, "16/16") && strstr(footer, "FUNC+LEFT"));
    assert(!strcmp(book_rows[4], "F16 FROM BUF4 NO TRACK"));
    assert(ram.occupied == 0xffff0u && !sketch_panel.selected);
    /* Suppress the hint for a live source, clipboard or assigned row. */
    rows[3].token = rows[19].token;
    redraw();
    assert(!strstr(footer, "FREE"));
    rows[3].token = 10;
    sketch_panel.clipboard = rows[19].reference;
    redraw();
    assert(!strstr(footer, "FREE"));
    sketch_panel.clipboard = 0;
    kit_bindings[15] = 20;
    sketch_panel_tick(&state);
    redraw();
    assert(!strstr(footer, "FREE"));
    kit_bindings[15] = 0;
    sketch_panel_tick(&state);
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    turn(0, -1);
    redraw();
    assert(strstr(title, "FREE F16") && sketch_panel.row == 19);
    tap_key(DK_TOOL_YES, 0);
    redraw();
    assert(releases == 1 && released == rows[19].reference);
    assert(strstr(footer, "RELEASING F16"));
    rows[19].token = 0;
    ticks(16);
    redraw();
    assert(!ram.waiting && strstr(title, "15/16") && !strcmp(book_rows[4], "F16 EMPTY"));
    assert(ram.occupied == 0x7fff0u && !assigns && !exports);
    return 0;
  }
  if (!strcmp(test, "ram-pattern-change")) {
    view_f1();
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    assert(ram.ref);
    ++session_revision;
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.mode == PANEL && !ram.ref && !releases && !assigns);
    /* The host switches between TRIG selection and the next tick. */
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.mode == ASSIGN);
    ++session_revision;
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(!assigns && sketch_panel.error == DK_LIVE_E_STALE);
    state.operation = freeze_result;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | rows[0].token;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    ++session_revision;
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(!assigns && !placements && !sketch_panel.assign_ref);
    /* Same epoch, same track and row on both sides of the switch. */
    binding = 1;
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    assert(sketch_panel.quick_track);
    ++session_revision;
    sketch_panel_tick(&state);
    assert(!sketch_panel.quick_track && !assigns && !placements);
    sketch_panel.clipboard = rows[4].reference;
    ++session_revision;
    tap_key(DK_TOOL_STOP, DK_TOOL_FUNC);
    assert(!sketch_panel.clipboard && !assigns);
    tap_key(DK_TOOL_RECORD, DK_TOOL_FUNC);
    assert(sketch_panel.copy_operation);
    close_panel();
    ++session_revision;
    ticks(16);
    assert(!sketch_panel.clipboard && !sketch_panel.copy_operation && !protected_ref);
    uint32_t initial_queries = save_reads;
    ticks(32);
    assert(save_reads == initial_queries);
    return 0;
  }
  if (!strcmp(test, "ram-release")) {
    view_f1();
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    redraw();
    assert(strstr(title, "FREE F1") && strstr(footer, "NO:CANCEL") && !releases);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    tap_key(DK_TOOL_NO, 0);
    assert(sketch_panel.mode == BOOK && sketch_panel.row == 4 && !ram.ref && !releases);
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_YES, 0);
    assert(releases == 1 && released == rows[4].reference);
    ticks(32);
    redraw();
    assert(strstr(title, "2/16") && strstr(footer, "RELEASING F1"));
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_YES, 0);
    assert(releases == 1 && sketch_panel.mode == BOOK);
    close_panel();
    sketch_panel_show();
    tap_key(DK_TOOL_DOWN_KEY, 0);
    for (unsigned i = 0; i < 4; ++i)
      tap_key(DK_TOOL_DOWN_KEY, 0);
    redraw();
    assert(strstr(footer, "RELEASING F1"));
    rows[4].token = 0; /* Completion has no assignment or publication event. */
    ticks(16);
    redraw();
    assert(strstr(title, "1/16") && strstr(footer, "ASSIGN"));
    assert(!strcmp(book_rows[4], "F1 EMPTY"));
    for (unsigned i = 0; i < 7; ++i)
      tap_key(DK_TOOL_DOWN_KEY, 0);
    redraw();
    assert(!strcmp(book_rows[1], "F8 FROM BUF4 NO TRACK"));
    assert(!reclaims && !assigns && !exports && !freezes);
    return 0;
  }
  if (!strcmp(test, "ram-timeout")) {
    view_f1();
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_YES, 0);
    row_error = DK_LIVE_E_DRAINING;
    ticks(16);
    assert(ram.waiting && releases == 1);
    row_error = DK_LIVE_E_LOAD;
    ticks(16);
    redraw();
    assert(!ram.waiting && !ram.ref && sketch_panel.error == DK_LIVE_E_LOAD);
    assert(strstr(title, "?/16") && !strstr(footer, "RELEASING"));
    return 0;
  }
  if (!strcmp(test, "ram-guards")) {
    view_f1();
    /* No tick between the assignment and the shortcut or confirmation. */
    kit_bindings[14] = 5;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    assert(!ram.ref && sketch_panel.error == RAM_PROTECTED);
    kit_bindings[14] = 0;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    assert(ram.ref);
    kit_bindings[15] = 5;
    tap_key(DK_TOOL_YES, 0);
    assert(!ram.ref && !releases && sketch_panel.error == RAM_PROTECTED);
    kit_bindings[15] = 0;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    assert(ram.ref);
    kit_error = DK_LIVE_E_ARGUMENT;
    tap_key(DK_TOOL_YES, 0);
    assert(!ram.ref && !releases && sketch_panel.error == DK_LIVE_E_STALE);
    kit_error = 0;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    assert(ram.ref);
    rows[2].token = rows[4].token;
    tap_key(DK_TOOL_YES, 0);
    assert(!ram.ref && !releases && sketch_panel.error == RAM_PROTECTED);
    rows[2].token = 9;
    sketch_panel.clipboard = rows[4].reference;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    assert(!ram.ref && sketch_panel.error == RAM_PROTECTED);
    sketch_panel.clipboard = 0;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    rows[4].reference = DK_LIVE_FROZEN | ++rows[4].token;
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.error == DK_LIVE_E_STALE);
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    state.epoch++;
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.error == DK_LIVE_E_STALE);
    state.epoch--;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    sketch_panel.row = 11;
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.error == DK_LIVE_E_STALE);
    sketch_panel.row = 4;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    state.preview_busy = 1;
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.error == RAM_BUSY);
    state.preview_busy = 0;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    sketch_panel.copy_operation = 99;
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.error == RAM_BUSY && !releases);
    sketch_panel.copy_operation = 0;
    assign_result = DK_LIVE_E_RESERVED;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_YES, 0);
    redraw();
    assert(releases == 1 && strstr(footer, "IN USE"));
    assign_result = DK_LIVE_E_DRAINING;
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_YES, 0);
    redraw();
    assert(releases == 2 && strstr(footer, "BUSY"));
    tap_key(DK_TOOL_LEFT, DK_TOOL_FUNC);
    state.epoch++;
    sketch_panel_tick(&state);
    assert(!opened && !ram.ref && !assigns && !exports);
    return 0;
  }
  if (!strcmp(test, "ram-reclaim")) {
    sketch_panel.clipboard = DK_LIVE_FROZEN | 23;
    assign_result = DK_LIVE_E_DRAINING;
    ticks(32);
    assert(reclaims == 2 && protected_ref == sketch_panel.clipboard && !sketch_panel.error);
    sketch_panel_show();
    state.export_busy = 1;
    ticks(16);
    state.export_busy = 0;
    state.phase = DK_LIVE_RECORDING;
    ticks(16);
    state.phase = DK_LIVE_IDLE;
    tap_key(DK_TOOL_YES, 0);
    ticks(16);
    tap_key(DK_TOOL_NO, 0);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    ticks(16);
    tap_key(DK_TOOL_NO, 0);
    tap_key(DK_TOOL_RECORD, DK_TOOL_FUNC);
    ticks(16);
    assert(reclaims == 2 && !releases && !assigns);
    state.operation = freeze_result;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 18;
    ticks(16);
    assert(reclaims == 3 && protected_ref == state.completed_ref);
    return 0;
  }
#endif
  if (!strcmp(test, "ram-song-trig")) {
    sketch_panel_show();
    turn(0, 1); /* BUF 2 at press, BUF 3 by the time we choose T16. */
    press(DK_TOOL_SONG, 0);
    turn(0, 1);
    send(DK_TOOL_FOCUSED, DK_TOOL_SONG, DK_TOOL_DOWN | DK_TOOL_REPEAT | DK_TOOL_HOLD, 0);
    redraw();
    assert(!freezes && strstr(footer, "BUF 2") && strstr(footer, "TRIG"));
    assert(send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_LAST, DK_TOOL_DOWN, 0));
    assert(send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_LAST, DK_TOOL_DOWN | DK_TOOL_REPEAT, 0));
    assert(freezes == 1 && freeze_source == 2 && !assigns && !placements);
    release(DK_TOOL_SONG, 0);
    assert(send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_LAST, 0, 0));
    assert(opened && !closes && !records);
    state.operation = freeze_result;
    state.phase = DK_LIVE_COMMITTING;
    sketch_panel_tick(&state);
    assert(!assigns);
    acknowledge(8);
    assert(opened && assigns == 1 && assigned_track == 15 && assigned_ref == (DK_LIVE_FROZEN | 8));
    assert(placements == SKETCHBOOK_RESTORE_TRIAL && !names && !exports);
    redraw();
    assert(!strstr(footer, "FROZEN") && !toast[0]);
    /* Multiple destinations share a pin. Repeating one cannot place twice. */
    ++freeze_result;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    tap_key(DK_TOOL_TRIG_FIRST + 8, 0);
    acknowledge(9);
    tap_key(DK_TOOL_TRIG_FIRST + 8, 0);
    release(DK_TOOL_SONG, 0);
    sketch_panel_tick(&state);
    assert(opened && !closes && freezes == 2 && assigns == 3 && assigned_track == 8);
    assert(assigned_ref == (DK_LIVE_FROZEN | 9) && placements == 3 * SKETCHBOOK_RESTORE_TRIAL);
    /* The next ordinary TRIG still leaves Sketchbook for native playback. */
    assert(!send(DK_TOOL_BACKGROUND, DK_TOOL_TRIG_LAST, DK_TOOL_DOWN, 0));
    assert(!opened && closes == 1);
  } else if (!strcmp(test, "ram-song-cancel")) {
    sketch_panel_show();
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_NO, 0);
    release(DK_TOOL_SONG, 0);
    assert(opened && !freezes);
    rows[0].token = 0;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    release(DK_TOOL_SONG, 0);
    assert(opened && !freezes && sketch_panel.error == DK_LIVE_E_EMPTY);
    rows[0].token = 7;
    press(DK_TOOL_SONG, 0);
    ++rows[0].token;
    tap_key(DK_TOOL_TRIG_LAST, 0);
    release(DK_TOOL_SONG, 0);
    assert(opened && !freezes && sketch_panel.error == DK_LIVE_E_STALE);
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    release(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_NO, 0);
    acknowledge(8);
    assert(opened && !assigns && !placements);
    ++freeze_result;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    tap_key(DK_TOOL_SRC, 0);
    release(DK_TOOL_SONG, 0);
    acknowledge(8);
    assert(!opened && !assigns && !placements);
    sketch_panel_show();
    ++freeze_result;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    release(DK_TOOL_SONG, 0);
    acknowledge(99);
    assert(sketch_panel.error == DK_LIVE_E_STALE && !assigns && !placements);
  } else if (!strcmp(test, "ram-trk-song")) {
    /* Start outside with T7 linked to BUF 3 and BUF 1 highlighted. */
    quick_chord(0);
    assert(!freezes && strstr(toast, "NO LIVE BUF"));
    binding = 5;
    quick_chord(1);
    assert(!freezes && strstr(toast, "ALREADY FROZEN"));
    toast[0] = 0;
    binding = 3;
    quick_chord(1);
    assert(freezes == 1 && freeze_source == 3 && !assigns && !shows);
    assert(!send(DK_TOOL_MAIN, DK_TOOL_PLAY, DK_TOOL_DOWN, 0));
    assert(!send(DK_TOOL_MAIN, DK_TOOL_TRIG_FIRST, DK_TOOL_DOWN, 0));
    sketch_panel_tick(&state);
    assert(!assigns && sketch_panel.quick_track == 7);
    acknowledge(9);
    assert(!opened && !shows && !records && assigns == 1 && assigned_track == 6);
    assert(assigned_ref == (DK_LIVE_FROZEN | 9) && !toast[0]);
    assert(placements == SKETCHBOOK_RESTORE_TRIAL);
    ++freeze_result;
    quick_chord(0);
    binding = 1;
    acknowledge(9);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    ++freeze_result;
    quick_chord(0);
    ++ctx.selected_track;
    acknowledge(7);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    ++freeze_result;
    quick_chord(1);
    tap_key(DK_TOOL_STOP, 0);
    acknowledge(7);
    assert(assigns == 1 && !opened);
    tap_key(DK_TOOL_SONG, 0);
    assert(opened && shows == 1);
    quick_chord(0);
    acknowledge(7);
    assert(opened && assigns == 2 && assigned_track == 7 && !records);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    assert(sketch_panel.mode == BOOK);
    tap_key(DK_TOOL_SRC, 0);
    assert(!opened);
    ++freeze_result;
    quick_chord(1);
    acknowledge(7);
    assert(!opened && assigns == 3 && shows == 1);
  } else if (!strcmp(test, "ram-chord-guards")) {
    sketch_panel_show();
    binding = 1;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    release(DK_TOOL_SONG, 0);
    ++session_revision;
    acknowledge(7);
    assert(!chord.pending && !assigns && !placements);
    close_panel();
    ++freeze_result;
    quick_chord(0);
    ++session_revision;
    acknowledge(7);
    assert(!sketch_panel.quick_track && !assigns && !placements && !opened);
    saved_phase = DK_LIVE_SAVE_RETRYABLE;
    quick_chord(1);
    assert(freezes == 2 && !assigns && !placements && strstr(toast, "RETRY SAVE"));
    saved_phase = DK_LIVE_SAVE_READY;
    sketch_panel_show();
    ++freeze_result;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    release(DK_TOOL_SONG, 0);
    assign_result = DK_LIVE_E_FORMAT;
    acknowledge(7);
    assert(assigns == 1 && !placements && !exports && opened);
    assert(sketch_panel.error == DK_LIVE_E_FORMAT);
    ++freeze_result;
    press(DK_TOOL_SONG, 0);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    release(DK_TOOL_SONG, 0);
    ++state.epoch;
    ++ctx.epoch;
    acknowledge(7);
    assert(!opened && !chord.pending && assigns == 1 && !placements);
  } else if (!strcmp(test, "ram-capacity")) {
    dk_live_capabilities_info core = {
        .live_capacity = 4, .snapshot_capacity = 8, .admission_capacity = 16};
    assert(!sketchbook_capacity(&core));
    core.snapshot_capacity = 16;
    core.admission_capacity = 20;
    assert(!sketchbook_capacity(&core));
    core.admission_capacity = 32;
    assert(sketchbook_capacity(&core));
    core.live_capacity = 5;
    assert(!sketchbook_capacity(&core));
  } else if (!strcmp(test, "ram-f16")) {
    kit_error = 0;
    binding = kit_bindings[9] = kit_bindings[15] = 20;
    ctx.selected_track = 15;
    rows[13] = (dk_live_reference_info){DK_LIVE_FROZEN | 87, 2, 87, 1};
    rows[19] = (dk_live_reference_info){DK_LIVE_FROZEN | 99, 3, 99, 1};
    sketch_panel_show();
    redraw();
    assert(strstr(title, "T16") && strstr(title, " F16"));
    tap_key(DK_TOOL_DOWN_KEY, 0);
    for (int i = 0; i < 13; ++i)
      turn(0, 1);
    redraw();
    assert(!strcmp(book_rows[3], "F10 FROM BUF3 NO TRACK"));
    for (int i = 0; i < 8; ++i)
      tap_key(DK_TOOL_DOWN_KEY, 0);
    redraw();
    assert(!strcmp(book_rows[4], "F16 FROM BUF4 T10 T16"));
    assert(sketch_panel.row == 19 && !sketch_panel.selected);
    turn(0, -1);
    assert(sketch_panel.row == 18);
    turn(0, 1);
    tap_key(DK_TOOL_RIGHT, 0);
    assert(audition_ref == rows[19].reference);
    tap_key(DK_TOOL_YES, 0);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(assigns == 1 && assigned_ref == rows[19].reference && assigned_track == 15);
    assert(!freezes && !placements && !exports);
  } else if (!strcmp(test, "ram-links")) {
    kit_error = 0;
    rows[1].token = 0;
    /* The freeze and BUF1 share audio today but have separate users. */
    rows[4] = (dk_live_reference_info){DK_LIVE_FROZEN | 7, 0, 7, 1};
    kit_bindings[1] = kit_bindings[8] = 1;
    kit_bindings[2] = 2;
    kit_bindings[15] = 5;
    sketch_panel_show();
    sketch_panel_tick(&state);
    redraw();
    assert(kit_reads && !strcmp(panel_links, "T2 T9"));
    assert(!strcmp(action_hint, "LINK") && !strcmp(key_hint_text, "YES"));
    turn(0, 1);
    redraw();
    assert(!strcmp(panel_links, "T3") && !strcmp(key_hint_text, "FUNC+SONG"));
    turn(0, -1);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    redraw();
    assert(!strcmp(book_rows[0], "BUF1 READY T2 T9"));
    assert(!strcmp(book_rows[1], "BUF2 EMPTY T3"));
    assert(!strcmp(book_rows[2], "BUF3 READY NO TRACK"));
    assert(!strcmp(book_rows[4], "F1 FROM BUF1 T16"));
    unsigned before = invalidations;
    sketch_panel_tick(&state);
    assert(invalidations == before);
    kit_bindings[15] = 0;
    sketch_panel_tick(&state);
    assert(invalidations == before + 1);
    redraw();
    assert(!strcmp(book_rows[4], "F1 FROM BUF1 NO TRACK"));
    for (unsigned t = 0; t < 16; ++t)
      kit_bindings[t] = 5;
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(book_rows[4], "F1 FROM BUF1 T1 +15"));
    assert(!strcmp(book_rows[1], "BUF2 EMPTY"));
    /* No stale labels or misleading NO TRACK when the kit is unknown. */
    ctx.epoch = 2;
    sketch_panel_tick(&state);
#if SKETCHBOOK_RESTORE_TRIAL
    assert(sketch_panel.mode == PANEL);
    tap_key(DK_TOOL_DOWN_KEY, 0);
#endif
    redraw();
    assert(!strcmp(book_rows[0], "BUF1 LIVE READY"));
    assert(!strcmp(book_rows[4], "F1 FROM BUF1"));
    ctx.epoch = 1;
    kit_bindings[15] = SKETCHBOOK_ROWS + 1;
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(book_rows[4], "F1 FROM BUF1"));
    kit_bindings[15] = 5;
    kit_error = DK_LIVE_E_ARGUMENT;
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(book_rows[0], "BUF1 LIVE READY"));
    tap_key(DK_TOOL_NO, 0);
    unsigned reads = kit_reads;
    sketch_panel_tick(&state);
    assert(kit_reads == reads && !assigns && !freezes && !exports);
  } else if (!strcmp(test, "ram-clean")) {
    sketch_panel_show();
    turn(0, 1);
    tap_key(DK_TOOL_RIGHT, 0);
    assert(audition_ref == 2 && !assigns && !freezes);
    state.preview_busy = 1;
    unsigned before = stops;
    tap_key(DK_TOOL_RIGHT, 0);
    assert(stops == before + 1);
    state.preview_busy = 0;
    tap_key(DK_TOOL_DOWN_KEY, 0);
    rows[4] = (dk_live_reference_info){DK_LIVE_FROZEN | 17, 2, 17, 1};
    for (int i = 0; i < 3; ++i) tap_key(DK_TOOL_DOWN_KEY, 0);
    tap_key(DK_TOOL_RIGHT, 0);
    assert(audition_ref == (DK_LIVE_FROZEN | 17) && !assigns && !exports);
  } else if (!strcmp(test, "ram-controls")) {
    binding = 3;
    sketch_panel_show();
    redraw();
    assert(strstr(title, "T7") && strstr(title, " B3"));
    assert(!strcmp(status_text, "READY"));
    turn(1, 1);
    turn(4, 1);
    turn(2, 1);
    turn(3, -1);
    turn(5, 1);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(records == 1 && captured.source == 0 && captured.channel == 1 &&
           captured.monitor == 0 && captured.length == 3 && captured.start == 1);
    turn(0, 1);
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(status_text, "B1 ARM"));
    state.phase = DK_LIVE_RECORDING;
    sketch_panel_tick(&state);
    redraw();
    assert(!strcmp(status_text, "B1 REC"));
    binding = 5;
    sketch_panel_tick(&state);
    redraw();
    assert(strstr(title, " F1"));
  } else if (!strcmp(test, "ram-takes")) {
    sketch_panel_show();
    tap_key(DK_TOOL_DOWN_KEY, 0);
    redraw();
    assert(strstr(footer, "ASSIGN") && !strstr(footer, "ACTIONS"));
    for (int i = 0; i < 4; ++i)
      tap_key(DK_TOOL_DOWN_KEY, 0);
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.mode == BOOK && sketch_panel.error == DK_LIVE_E_EMPTY);
    rows[4] = (dk_live_reference_info){DK_LIVE_FROZEN | 17, 2, 17, 1};
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.mode == ASSIGN);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(assigns == 1 && assigned_track == 15 && assigned_ref == (DK_LIVE_FROZEN | 17));
    redraw();
    assert(!strstr(footer, "FROZEN") && !names && !exports && !freezes);
    turn(0, 1);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    tap_key(DK_TOOL_YES, 0);
    tap_key(DK_TOOL_TRIG_FIRST + 8, 0);
    redraw();
    assert(assigns == 2 && assigned_track == 8 && assigned_ref == 2);
    assert(!strstr(footer, "LINKED TO") && !toast[0]);
  } else if (!strcmp(test, "ram-retry")) {
    saved_phase = DK_LIVE_SAVE_RETRYABLE;
    binding = 1;
    sketch_panel_show();
    state.export_busy = 1;
    sketch_panel_tick(&state);
    state.export_busy = 0;
    state.export_result = DK_E_BUSY;
    sketch_panel_tick(&state);
    redraw();
    assert(strstr(footer, "FUNC+RIGHT"));
    tap_key(DK_TOOL_RIGHT, 0);
    assert(audition_ref == 1 && !retries);
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    assert(!freezes && !assigns && !retries && sketch_panel.mode == PANEL);
    turn(0, 1);
    turn(0, 1);
    tap_key(DK_TOOL_YES, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(assigns == 1 && assigned_ref == 3 && !placements);
    tap_key(DK_TOOL_DOWN_KEY, 0);
    tap_key(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_NO, 0);
    focused = 0;
    tap_key(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    focused = 1;
    assert(!retries);
    assign_result = DK_LIVE_E_DRAINING;
    press(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    send(DK_TOOL_BACKGROUND, DK_TOOL_RIGHT, DK_TOOL_DOWN | DK_TOOL_REPEAT, DK_TOOL_FUNC);
    release(DK_TOOL_RIGHT, 0);
    redraw();
    assert(retries == 1 && strstr(footer, "FUNC+RIGHT"));
    assign_result = 0;
    tap_key(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    tap_key(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    redraw();
    assert(retries == 2 && strstr(footer, "SAVING TAKE"));
    assert(!freezes && !placements && assigns == 1 && !exports);
    saved_phase = DK_LIVE_SAVE_READY;
    state.operation = 11;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 9;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    assert(sketch_panel.mode == ASSIGN);
    saved_phase = DK_LIVE_SAVE_RETRYABLE;
    tap_key(DK_TOOL_TRIG_LAST, 0);
    redraw();
    assert(assigns == 1 && !placements && strstr(footer, "FUNC+RIGHT"));
    ctx.epoch = 2;
    tap_key(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    assert(retries == 2);
  } else if (!strcmp(test, "ram-partial")) {
    saved_phase = DK_LIVE_SAVE_PARTIAL;
    skipped = (1u << 15) | (1u << 1);
    save_error = DK_E_NOFILE;
    sketch_panel_show();
    redraw();
    assert(strstr(footer, "T2 FILE MISSING") && strstr(footer, "+MORE"));
    skipped = 1u << 15;
    save_error = DK_LIVE_E_STALE;
    unsigned before = invalidations;
    sketch_panel_tick(&state);
    redraw();
    assert(invalidations > before && !strcmp(footer, "T16 TRACK CHANGED"));
    tap_key(DK_TOOL_RIGHT, DK_TOOL_FUNC);
    assert(!retries);
    state.operation = 11;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 7;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(assigns == 1 && placements == 1);
    saved_phase = DK_LIVE_SAVED;
    saved_tracks = 1;
    sketch_panel_tick(&state);
    redraw();
    assert(!strstr(footer, "FROZEN") && !strstr(footer, "SAVING"));
    /* The temporary F number disappears after transfer to the project. */
    ctx.selected_track = 0;
    binding = 0;
    sketch_panel_show();
    redraw();
    assert(strstr(title, "T1 SAV"));
  } else if (!strcmp(test, "ram-unsupported")) {
    saved_phase = DK_LIVE_SAVE_RAM_ONLY;
    sketch_panel_show();
    redraw();
    assert(strstr(footer, "RAM ONLY"));
    state.operation = 11;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 7;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    redraw();
    assert(assigns == 1 && !placements && !exports && !retries);
    assert(strstr(footer, "RAM ONLY") && !strstr(footer, "T16"));
  } else if (!strcmp(test, "ram-save-policy")) {
    sketch_panel_show();
    tap_key(DK_TOOL_YES, 0);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(assigns == 1 && !exports && !placements);
    state.operation = 11;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 7;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_NO, 0);
    assert(assigns == 1 && !exports && !placements);
    assign_result = DK_LIVE_E_FORMAT;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(assigns == 2 && !exports && !placements);
    assign_result = 0;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(assigns == 3 && assigned_track == 15);
    assert(exports == SKETCHBOOK_FREEZE_EXPORT_TRIAL);
    assert(placements == SKETCHBOOK_RESTORE_TRIAL);
    if (exports)
      assert(exported_token == 7 && exported_epoch == state.epoch);
    binding = 3;
    freeze_result = 12;
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    state.operation = 12;
    state.completed_ref = DK_LIVE_FROZEN | 9;
    sketch_panel_tick(&state);
    sketch_panel_tick(&state);
    assert(assigns == 4 && assigned_track == 6);
    assert(exports == 2 * SKETCHBOOK_FREEZE_EXPORT_TRIAL);
    assert(placements == 2 * SKETCHBOOK_RESTORE_TRIAL);
    if (exports)
      assert(exported_token == 9 && exported_epoch == state.epoch);
  } else if (!strcmp(test, "ram-quick-freeze")) {
    sketch_panel_show();
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    assert(!freezes && sketch_panel.error == NO_LIVE_LINK);
    binding = 5;
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    assert(!freezes && sketch_panel.error == ALREADY_HELD);
    binding = 3;
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    assert(freezes == 1 && freeze_source == 3 && sketch_panel.selected == 0 && !assigns);
    state.operation = 10;
    state.phase = DK_LIVE_IDLE;
    sketch_panel_tick(&state);
    assert(sketch_panel.quick_track == 7 && !assigns);
    state.operation = 11;
    state.phase = DK_LIVE_COMMITTING;
    sketch_panel_tick(&state);
    assert(!assigns);
    state.phase = DK_LIVE_IDLE;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 9;
    sketch_panel_tick(&state);
    sketch_panel_tick(&state);
    assert(assigns == 1 && assigned_track == 6 && assigned_ref == state.completed_ref);
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    binding = 2;
    sketch_panel_tick(&state);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    ctx.selected_track = 7;
    sketch_panel_tick(&state);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    tap_key(DK_TOOL_UP, DK_TOOL_FUNC);
    tap_key(DK_TOOL_NO, 0);
    sketch_panel_tick(&state);
    assert(!opened && !sketch_panel.quick_track && assigns == 1);
  } else if (!strcmp(test, "long-step")) {
    sketch_panel_show();
    turn(5, 1);
    turn(5, 1);
    turn_with_mods(6, 1, DK_TOOL_FUNC);
    assert(sketch_panel.steps[0] == 17);
    turn(6, -1);
    assert(sketch_panel.steps[0] == 16);
    for (int i = 0; i < 9; ++i)
      turn_with_mods(6, 1, DK_TOOL_FUNC);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(records == 1 && captured_step == 128);
    turn_with_mods(6, -1, DK_TOOL_FUNC);
    assert(sketch_panel.steps[0] == 112 && sketch_panel.armed_step == 128);
    turn(0, 1);
    turn_with_mods(6, -1, DK_TOOL_FUNC);
    assert(sketch_panel.steps[1] == 1);
    turn(5, 1);
    turn(5, 1);
    native_pattern_steps = 64;
    sketch_panel_tick(&state);
    for (int i = 0; i < 6; ++i)
      turn_with_mods(6, 1, DK_TOOL_FUNC);
    turn(6, 1);
    assert(sketch_panel.steps[1] == 64 && sketch_panel.steps[0] == 64);
    assert(sketch_panel.armed_step == 128 && captured_step == 128);
    native_pattern_steps = 0;
    turn(6, -1);
    assert(!step_limit && sketch_panel.steps[1] == 64);
    state.phase = DK_LIVE_IDLE;
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(records == 1 && sketch_panel.error == DK_LIVE_E_CLOCK);
    tap_key(DK_TOOL_SONG, 0);
    native_pattern_steps = 37;
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(!opened && records == 2 && captured_step == 37);
    assert(sketch_panel.steps[0] == 37 && sketch_panel.steps[1] == 37);
    native_pattern_steps = 128;
    sketch_panel_show();
    assert(step_limit == 128 && sketch_panel.steps[1] == 37);
    turn(6, 1);
    assert(sketch_panel.steps[1] == 38);
  } else if (!strcmp(test, "step-cue") || !strcmp(test, "legacy-caps")) {
    sketch_panel_show();
    turn(5, 1);
    turn(5, 1);
    for (int i = 0; i < 12; ++i)
      turn(6, 1);
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(recorded_ref == 1 && records == 1);
    if (!strcmp(test, "legacy-caps")) {
      assert(captured.start == DK_LIVE_START_NOW && !captured_step);
    } else {
      assert(captured.start == DK_LIVE_START_STEP && captured_step == 13);
      for (int i = 0; i < 16; ++i)
        turn(6, 1);
      assert(sketch_panel.steps[0] == 16);
      turn(0, 1);
      assert(sketch_panel.armed_step == 13 && sketch_panel.operation_buffer == 0);
      assert(sketch_panel.steps[1] == 1);
    }
  } else if (!strcmp(test, "song-gestures")) {
    tap_key(DK_TOOL_SONG, 0);
    assert(opened && shows == 1 && !records && !freezes);
    tap_key(DK_TOOL_SONG, 0);
    assert(!opened && closes == 1);
    press(DK_TOOL_SONG, DK_TOOL_FUNC);
    send(DK_TOOL_MAIN, DK_TOOL_SONG, DK_TOOL_DOWN | DK_TOOL_REPEAT,
         DK_TOOL_FUNC);
    release(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(records == 1 && !opened);
    state.phase = DK_LIVE_RECORDING;
    press(DK_TOOL_SONG, 0);
    press(DK_TOOL_FUNCTION, DK_TOOL_FUNC);
    release(DK_TOOL_SONG, DK_TOOL_FUNC);
    release(DK_TOOL_FUNCTION, 0);
    assert(finishes == 1 && records == 1);
    state.phase = DK_LIVE_ARMED;
    tap_key(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(cancels == 1);
    state.phase = DK_LIVE_IDLE;
    press(DK_TOOL_SONG, 0);
    send(DK_TOOL_MAIN, DK_TOOL_SONG,
         DK_TOOL_DOWN | DK_TOOL_REPEAT | DK_TOOL_HOLD, 0);
    send(DK_TOOL_MAIN, DK_TOOL_SONG,
         DK_TOOL_DOWN | DK_TOOL_REPEAT | DK_TOOL_HOLD, 0);
    release(DK_TOOL_SONG, 0);
    assert(freezes == 1 && !opened);
    press(DK_TOOL_SONG, 0);
    send(DK_TOOL_ABANDONED, DK_TOOL_SONG, 0, 0);
    assert(!sketch_panel.song_mode && !opened);
  } else if (!strcmp(test, "preferences-and-latching")) {
    sketch_panel_show();
    for (int i = 0; i < 4; ++i)
      assert(sketch_panel.preferences[i].source == SKETCHBOOK_SOURCE_MAIN);
    turn(1, 1);
    turn(2, 1);
    turn(3, 1);
    turn(4, 1);
    turn(5, 1);
    press(DK_TOOL_SONG, DK_TOOL_FUNC);
    turn(0, 1);
    release(DK_TOOL_SONG, DK_TOOL_FUNC);
    assert(recorded_ref == 1 && captured.source == 1 &&
           captured.channel == 1 && captured.length == 5 &&
           captured.monitor == 1 && captured.start == 1);
    assert(sketch_panel.selected == 1 &&
           sketch_panel.preferences[1].source == SKETCHBOOK_SOURCE_MAIN &&
           sketch_panel.preferences[1].length == 4);
    turn(1, -1);
    turn(1, -1);
    assert(captured.source == 1);
    turn(0, -1);
    assert(sketch_panel.preferences[0].source == 1);
    for (int i = 0; i < 30; ++i)
      turn(1, -1);
    assert(sketch_panel.preferences[0].source == 0);
    for (int i = 0; i < 30; ++i)
      turn(1, 1);
    assert(sketch_panel.preferences[0].source == 18);
  } else if (!strcmp(test, "navigation-and-cancel")) {
    sketch_panel_show();
    state.phase = DK_LIVE_RECORDING;
    assert(send(DK_TOOL_BACKGROUND, DK_TOOL_STOP, DK_TOOL_DOWN, 0) == 0 &&
           cancels == 1 && opened);
    assert(send(DK_TOOL_BACKGROUND, DK_TOOL_SRC, DK_TOOL_DOWN, 0) == 0 &&
           !opened && stops);
    sketch_panel_show();
    press(DK_TOOL_NO, 0);
    assert(cancels == 2 && !opened);
    state.phase = DK_LIVE_IDLE;
    sketch_panel_show();
    tap_key(DK_TOOL_DOWN_KEY, 0);
    assert(sketch_panel.mode == BOOK);
    for (int i = 0; i < 20; ++i)
      tap_key(DK_TOOL_DOWN_KEY, 0);
    assert(sketch_panel.row == SKETCHBOOK_ROWS - 1);
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.mode == ACTIONS);
    tap_key(DK_TOOL_NO, 0);
    assert(sketch_panel.mode == BOOK);
  } else if (!strcmp(test, "assignment-and-copy")) {
    sketch_panel_show();
    turn(0, 1);
    tap_key(DK_TOOL_YES, 0);
    assert(sketch_panel.mode == ASSIGN);
    turn(0, 1);
    tap_key(DK_TOOL_TRIG_FIRST + 3, 0);
    assert(assigns == 1 && assigned_ref == 2 && assigned_track == 3 && opened);
    tap_key(DK_TOOL_RECORD, DK_TOOL_FUNC);
    assert(sketch_panel.copy_operation == 11 && !sketch_panel.clipboard);
    tap_key(DK_TOOL_STOP, DK_TOOL_FUNC);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_DRAINING);
    state.operation = 11;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 19;
    sketch_panel_tick(&state);
    tap_key(DK_TOOL_STOP, DK_TOOL_FUNC);
    assert(assigns == 2 && assigned_ref == (DK_LIVE_FROZEN | 19) &&
           assigned_track == 6);
    freeze_result = DK_LIVE_E_SNAPSHOTS;
    tap_key(DK_TOOL_RECORD, DK_TOOL_FUNC);
    assert(!sketch_panel.clipboard && !sketch_panel.copy_operation);
    tap_key(DK_TOOL_STOP, DK_TOOL_FUNC);
    assert(assigns == 2 && sketch_panel.error == DK_LIVE_E_EMPTY);
    freeze_result = 12;
    tap_key(DK_TOOL_RECORD, DK_TOOL_FUNC);
    state.operation = 13;
    state.completed_ref = DK_LIVE_FROZEN | 20;
    sketch_panel_tick(&state);
    assert(!sketch_panel.copy_operation && !sketch_panel.clipboard);
  } else if (!strcmp(test, "freeze-to-track")) {
    sketch_panel_show();
    sketch_panel.clipboard = DK_LIVE_FROZEN | 33;
    turn(0, 1);
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    assert(freezes == 1 && freeze_source == 2 && sketch_panel.mode == ASSIGN);
    state.phase = DK_LIVE_RECORDING;
    state.operation = 11;
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(!assigns && sketch_panel.mode == ASSIGN);
    state.phase = DK_LIVE_IDLE;
    state.result = DK_LIVE_DONE;
    state.completed_ref = DK_LIVE_FROZEN | 8;
    sketch_panel_tick(&state);
    assert(!assigns);
    tap_key(DK_TOOL_TRIG_LAST, 0);
    assert(assigns == 1 && assigned_track == 15 && assigned_ref == state.completed_ref);
    assert(sketch_panel.clipboard == (DK_LIVE_FROZEN | 33));
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    tap_key(DK_TOOL_NO, 0);
    sketch_panel_tick(&state);
    assert(assigns == 1 && sketch_panel.mode == PANEL);
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    state.operation++;
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    state.operation = 11;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    state.completed_ref++;
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    state.completed_ref--;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    state.epoch++;
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(assigns == 1 && sketch_panel.error == DK_LIVE_E_STALE);
    state.epoch--;
    freeze_result = DK_LIVE_E_SNAPSHOTS;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    assert(sketch_panel.mode == PANEL && sketch_panel.error == DK_LIVE_E_SNAPSHOTS);
    rows[1].token = 0;
    tap_key(DK_TOOL_YES, DK_TOOL_FUNC);
    assert(sketch_panel.mode == PANEL && sketch_panel.error == DK_LIVE_E_EMPTY);
    tap_key(DK_TOOL_YES, 0);
    tap_key(DK_TOOL_TRIG_FIRST, 0);
    assert(assigns == 2 && assigned_ref == 2 && assigned_track == 0);
  } else if (!strcmp(test, "name-release-and-identity")) {
    sketch_panel_show();
    save_gesture();
    assert(!exports && !strcmp(initial_name, "Take"));
    rows[0].token = 99;
    accept_name(name_arg, "My take");
    assert(exports == 1 && exported_token == 7 && exported_epoch == 1 &&
           !strcmp(export_path, "Sketchbook/My take"));
    names = 0;
    save_gesture();
    assert(!strcmp(initial_name, "My take"));
    export_result = DK_E_EXISTS;
    accept_name(name_arg, "Already saved");
    assert(sketch_panel.error == DK_E_EXISTS);
    names = 0;
    save_gesture();
    assert(!strcmp(initial_name, "Already saved"));
    ctx.epoch = 2;
    accept_name(name_arg, "Stale");
    assert(exports == 2 && sketch_panel.error == DK_LIVE_E_STALE);
  } else if (!strcmp(test, "project-clears-intent")) {
    sketch_panel_show();
    save_gesture();
    sketch_panel.clipboard = DK_LIVE_FROZEN | 7;
    sketch_panel.copy_operation = 88;
    turn(0, 1);
    state.epoch = ctx.epoch = 2;
    sketch_panel_tick(&state);
    assert(!opened && !sketch_panel.clipboard && !sketch_panel.copy_operation &&
           !sketch_panel.name_pending && !sketch_panel.selected);
    accept_name(name_arg, "Late");
    assert(!exports && sketch_panel.error == DK_LIVE_E_STALE);
  } else
    assert(0);
  return 0;
}
