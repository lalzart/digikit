/* Sketchbook workflow policy. Only public SDK handles and immutable identities
 * cross this boundary; native objects, recorder ownership and backing do not.
 */
#include "panel.h"
#include "links.h"
/* Opt-in proof on a disposable emulator card. Ordinary builds stay RAM only. */
#ifndef SKETCHBOOK_FREEZE_EXPORT_TRIAL
#define SKETCHBOOK_FREEZE_EXPORT_TRIAL 0
#endif
#include <dk/core/status.h>
#include <dk/core/text.h>
#include <dk/platform/tool_view.h>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",            \
                     "no-tree-loop-distribute-patterns")
#endif

enum panel_mode { PANEL, BOOK, ACTIONS, ASSIGN };
enum song_gesture { SONG_IDLE, SONG_TAP, SONG_USED, SONG_LONG, SONG_PLACE, SONG_CANCELLED };
struct sketch_panel_state {
  uint32_t mode, selected, row, action, assign_ref, release_key;
  uint32_t song_mode, song_buffer, epoch, operation_buffer;
  uint32_t clipboard, copy_operation, copy_epoch, name_pending;
  uint32_t name_token, name_epoch, name_serial, dirty, draws;
  int32_t error;
  dk_live_config preferences[SKETCHBOOK_LIVE];
  char name[53];
  uint32_t steps[SKETCHBOOK_LIVE], armed_step, armed_operation;
  uint32_t assign_operation, assign_epoch;
  uint32_t quick_track, quick_binding, receipt_track, receipt_ref;
  uint32_t track, binding;
};
struct sketch_panel_state sketch_panel;
static dk_live_samples *service;
static dk_ui *feedback;
/* Keep physical releases separate from pending work. The last TRIG can
 * come up after SONG or after navigation has already closed the panel. */
static struct {
  uint32_t trk, held_trigs, chosen, pending, outside, token;
} chord;

static void cancel_placement(void) {
  sketch_panel.quick_track = chord.pending = chord.outside = 0;
  if (sketch_panel.song_mode)
    sketch_panel.song_mode = SONG_CANCELLED;
  sketch_panel.dirty = 1;
}
static uint32_t track_input, ext_input, has_key, loading;
static enum { KEY_OFF, KEY_WAIT, KEY_PLAYING } key_take;
static uint32_t has_step, has_long_step, step_limit, private_ram, has_clean;
enum { NO_LIVE_LINK = -201, ALREADY_HELD = -202 };
/* Keep the old context requests on providers without the extension. */
#if SKETCHBOOK_RESTORE_TRIAL
enum { RAM_PROTECTED = -203, RAM_BUSY = -204 };
static struct {
  uint32_t row, ref, epoch, waiting, ticks, occupied;
} ram;
static dk_live_session_context disk;
/* A pattern change can leave the recorder epoch intact. Invalidate gestures
 * even when the incoming pattern uses the same track and row numbers. */
static int read_save(void) {
  uint32_t revision = disk.revision;
  uint32_t previous = disk.save.phase, mask = disk.save.frames, tracks = disk.save.tracks;
  int32_t error = disk.save.error;
  if (dk_live_v1_context(service, &disk, sizeof disk) ||
      disk.save.track.pattern.context.epoch != sketch_panel.epoch) {
    disk.revision = 0;
    disk.save.phase = DK_LIVE_SAVE_FAILED;
  }
  if (revision && revision != disk.revision) {
    sketch_panel.mode = PANEL;
    cancel_placement();
    sketch_panel.receipt_track = 0;
    sketch_panel.assign_ref = sketch_panel.assign_operation = sketch_panel.assign_epoch = 0;
    sketch_panel.clipboard = sketch_panel.copy_operation = 0;
    sketch_panel.release_key = 0;
    sketch_panel.error = 0;
    ram.ref = ram.waiting = ram.occupied = 0;
    sketch_panel.dirty = 1;
    return 0;
  }
  if (previous != disk.save.phase || tracks != disk.save.tracks ||
      (disk.save.phase == DK_LIVE_SAVE_PARTIAL && (mask != disk.save.frames || error != disk.save.error)))
    sketch_panel.dirty = 1;
  return disk.revision != 0;
}
#endif
static int read_track(void) {
#if SKETCHBOOK_RESTORE_TRIAL
  read_save();
#endif
  dk_live_track_context selected;
  uint32_t track = 0, binding = 0;
  if (dk_live_v1_context(service, &selected, sizeof selected) == 0 &&
      selected.pattern.context.epoch == sketch_panel.epoch &&
      selected.pattern.context.selected_track < 16 && selected.selected_binding <= SKETCHBOOK_ROWS) {
    track = selected.pattern.context.selected_track + 1;
    binding = selected.selected_binding;
  }
  if (sketch_panel.track != track || sketch_panel.binding != binding)
    sketch_panel.dirty = 1;
  sketch_panel.track = track;
  sketch_panel.binding = binding;
  return track != 0;
}
static dk_tool_view *view;
static uint32_t buffers[SKETCHBOOK_LIVE];
static dk_live_status_info observed;
static struct sketch_links book_links;
static unsigned link_ticks;
static dk_tool_light_fn *write_lights;
static struct {
  uint32_t known, linked, targets, pixels, remaining;
} indicators;
/* A pattern edit changes future cues on all four buffers. An admitted cue
 * keeps its own target until the recorder completes or cancels it. */
static void refresh_step_limit(void) {
  if (!has_long_step)
    return;
  dk_live_pattern_context info;
  uint32_t limit = 0;
  if (dk_live_v1_context(service, &info, sizeof info) == 0 &&
      info.pattern_steps <= 128)
    limit = info.pattern_steps;
  if (limit == step_limit)
    return;
  step_limit = limit;
  if (limit)
    for (uint32_t i = 0; i < SKETCHBOOK_LIVE; ++i)
      if (sketch_panel.steps[i] > limit)
        sketch_panel.steps[i] = limit;
  sketch_panel.dirty = 1;
}

static void defaults(void) {
  for (uint32_t i = 0; i < SKETCHBOOK_LIVE; ++i) {
    dk_live_config *p = &sketch_panel.preferences[i];
    sketch_panel.steps[i] = 1;
    p->source = SKETCHBOOK_SOURCE_MAIN;
    p->channel = track_input ? 3 : 0;
    p->length = 4;
    p->monitor = p->start = 0;
  }
}
static int32_t result(int32_t rc) {
  sketch_panel.error = rc < 0 ? rc : 0;
  sketch_panel.dirty = 1;
  return rc;
}
static const char *reason(int32_t rc) {
  switch (rc) {
#if SKETCHBOOK_RESTORE_TRIAL
  case RAM_PROTECTED:
    return "TAKE IN USE";
  case RAM_BUSY:
    return "RAM BUSY - TRY AGAIN";
#endif
  case NO_LIVE_LINK:
    return "TRACK HAS NO LIVE BUF";
  case ALREADY_HELD:
    return "TRACK ALREADY FROZEN";
  case DK_LIVE_E_RECORDING:
    return "RECORDING ACTIVE";
  case DK_LIVE_E_IDENTITIES:
    return "SESSION TAKE LIMIT";
  case DK_LIVE_E_RAM:
  case DK_E_NOMEM:
    return "INSUFFICIENT RAM";
  case DK_LIVE_E_RESERVED:
    return "BUFFER UNAVAILABLE";
  case DK_LIVE_E_TOO_LONG:
    return "OVER 30 SECOND LIMIT";
  case DK_LIVE_E_EMPTY:
    return "NO TAKE IN THIS BUFFER";
  case DK_LIVE_E_STALE:
    return "TAKE OR PROJECT CHANGED";
  case DK_LIVE_E_LOAD:
    return "SAMPLE LOAD FAILED";
  case DK_LIVE_E_SHORT:
    return "TAKE TOO SHORT";
  case DK_LIVE_E_CUE_PLAYING:
    return "STOP TO AUDITION";
  case DK_LIVE_E_FREEZE_REQUIRED:
    return "FREEZE WITH SONG+TRIG";
  case DK_LIVE_E_FORMAT:
    return private_ram ? "TRY ONESHOT OR GRID" : "USE AN ONESHOT TRACK";
  case DK_LIVE_E_CONTEXT:
    return "TRANSPORT CHANGED";
  case DK_LIVE_E_DRAINING:
    return "FINISHING PREVIOUS WORK";
  case DK_LIVE_E_TEMPO:
    return "TEMPO CHANGED";
  case DK_LIVE_E_SNAPSHOTS:
#if SKETCHBOOK_RESTORE_TRIAL
    if (private_ram)
      return "FROZEN FULL  DOWN:RAM";
#endif
    return "FROZEN TAKE LIMIT";
  case DK_LIVE_E_CLOCK:
    if (has_long_step &&
        sketch_panel.preferences[sketch_panel.selected].start == DK_LIVE_START_STEP)
      return "USE PATTERN MODE 1X";
    return "USE 16 STEPS NORMAL";
  case DK_LIVE_E_STEP_RANGE:
    return "STEP PAST PATTERN END";
  case DK_LIVE_E_STEP_STOPPED:
    return "START TRANSPORT FIRST";
  case DK_LIVE_E_STEP_MISSED:
    return "STEP MISSED";
  case DK_LIVE_E_PREVIEW_ACTIVE:
    return "STOP PREVIOUS PREVIEW";
  case DK_LIVE_E_READBACK_ACTIVE:
    return "PREVIEW/EXPORT ACTIVE";
  case DK_LIVE_E_READBACK:
    return "TAKE READ FAILED";
  case DK_LIVE_E_EXPORT_ACTIVE:
    return "EXPORT ALREADY ACTIVE";
  case DK_LIVE_E_RECORDER_IN_USE:
    return "RECORDER IS IN USE";
  case DK_E_EXISTS:
    return "FILENAME ALREADY EXISTS";
  default:
    return "REQUEST REFUSED";
  }
}
static int32_t entry(uint32_t row, dk_live_reference_info *out) {
  if (row >= SKETCHBOOK_ROWS)
    return DK_LIVE_E_ARGUMENT;
  int frozen = row >= SKETCHBOOK_LIVE;
  return dk_live_v1_reference(service, frozen, frozen ? row - SKETCHBOOK_LIVE : row,
                              out, sizeof(*out));
}
static uint32_t reference(uint32_t row) {
  dk_live_reference_info r;
  return entry(row, &r) == 0 ? r.reference : 0;
}
#if SKETCHBOOK_RESTORE_TRIAL
#include "panel-ram.inc"
#endif
static void close_panel(void) {
  dk_live_v1_preview_stop(service);
  dk_tool_view_v1_close(view);
}
static void closed(void *arg) {
  (void)arg;
  dk_live_v1_preview_stop(service);
#if SKETCHBOOK_RESTORE_TRIAL
  if (!ram.waiting)
    ram.ref = 0;
#endif
  if (private_ram)
    sketch_panel.mode = PANEL;
  sketch_panel.name_pending = sketch_panel.release_key = 0;
  cancel_placement();
  sketch_panel.receipt_track = 0;
  /* Any late native editor callback belongs to the closed view. */
  ++sketch_panel.name_serial;
}
void sketch_panel_show(void) {
  refresh_step_limit();
  if (private_ram) {
    read_track();
    link_ticks = 0;
    sketch_links_read(&book_links, service, sketch_panel.epoch);
  }
  sketch_panel.mode = PANEL;
  sketch_panel.dirty = 1;
  result(dk_tool_view_v1_show(view));
}
static void record_toggle(uint32_t buffer) {
  sketch_panel.receipt_track = 0;
  dk_live_status_info status;
  if (dk_live_v1_status(service, &status, sizeof(status)) < 0)
    return;
  int32_t rc;
  if (status.phase == DK_LIVE_RECORDING)
    rc = dk_live_v1_finish(service);
  else if (status.phase == DK_LIVE_ARMED) {
    rc = dk_live_v1_cancel(service);
    if (rc >= 0)
      key_take = KEY_OFF;
  }
  else if (status.phase != DK_LIVE_IDLE)
    rc = DK_LIVE_E_DRAINING;
  else {
    dk_live_config *config = &sketch_panel.preferences[buffer];
    uint32_t step = 0;
    if (config->start == DK_LIVE_START_STEP) {
      refresh_step_limit();
      if (!step_limit) {
        result(DK_LIVE_E_CLOCK);
        return;
      }
      step = sketch_panel.steps[buffer];
      dk_live_step_config cue = {*config, step};
      rc = dk_live_v1_record(service, buffers[buffer], &cue, sizeof cue);
    } else {
      rc = dk_live_v1_record(service, buffers[buffer], config, sizeof *config);
    }
    if (rc > 0) {
      key_take = config->start == DK_LIVE_START_KEY ? KEY_WAIT : KEY_OFF;
      sketch_panel.operation_buffer = buffer;
      sketch_panel.armed_step = step;
      sketch_panel.armed_operation = (uint32_t)rc;
    }
  }
  result(rc);
}
#include "panel-placement.inc"
static void name_accepted(void *arg, const char *name) {
  dk_live_context_info context;
  if ((uint32_t)(uintptr_t)arg != sketch_panel.name_serial ||
      dk_live_v1_context(service, &context, sizeof(context)) < 0 ||
      context.epoch != sketch_panel.name_epoch) {
    result(DK_LIVE_E_STALE);
    return;
  }
  if (dk_text_len(name) >= sizeof(sketch_panel.name)) {
    result(DK_LIVE_E_ARGUMENT);
    return;
  }
  dk_text_copy(sketch_panel.name, sizeof(sketch_panel.name), name);
  char path[64];
  dk_text_cat(path, sizeof(path), "Sketchbook/", name);
  result(dk_live_v1_export_take(service, sketch_panel.name_token,
                                sketch_panel.name_epoch, path));
  sketch_panel.mode = BOOK;
}
static void open_name(void) {
  dk_live_reference_info r;
  int32_t rc = entry(sketch_panel.row, &r);
  if (rc < 0 || !r.token) {
    result(rc < 0 ? rc : DK_LIVE_E_EMPTY);
    return;
  }
  sketch_panel.name_token = r.token;
  sketch_panel.name_epoch = r.epoch;
  ++sketch_panel.name_serial;
  result(dk_tool_view_v1_name(
      view, "Save to +Drive", sketch_panel.name[0] ? sketch_panel.name : "Take",
      52, name_accepted, (void *)(uintptr_t)sketch_panel.name_serial));
}

#include "panel-input.inc"

/* Read the assignment by row identity, never by comparing audio addresses.
 * Two live/frozen sources may share a take but respond differently to REC. */
static int destinations(uint32_t *linked, uint32_t *targets) {
  dk_live_destinations map;
  if (sketch_panel.assign_epoch != sketch_panel.epoch ||
      dk_live_v1_context(service, &map, sizeof map) ||
      map.kit.track.pattern.context.epoch != sketch_panel.epoch)
    return 0;
  uint32_t ref = sketch_panel.assign_ref, row = 0;
  if (ref & DK_LIVE_FROZEN) {
    /* A new freeze may still be waiting for its DSP pin. Never light a
     * different generation that moved into the same RAM position. */
    if (!sketch_panel.assign_operation) {
      dk_live_reference_info r;
      if (sketch_panel.row < SKETCHBOOK_LIVE || sketch_panel.row >= SKETCHBOOK_ROWS ||
          entry(sketch_panel.row, &r) || r.epoch != sketch_panel.epoch || r.reference != ref)
        return 0;
      row = sketch_panel.row + 1;
    }
  } else {
    for (uint32_t i = 0; i < SKETCHBOOK_LIVE; ++i)
      if (buffers[i] == ref)
        row = i + 1;
    if (!row)
      return 0;
  }
  uint32_t users = 0;
  for (uint32_t i = 0; i < 16; ++i) {
    if (map.kit.bindings[i] > SKETCHBOOK_ROWS)
      return 0;
    if (row && map.kit.bindings[i] == row)
      users |= 1u << i;
  }
  *targets = map.supported & 0xffffu;
  *linked = users & *targets;
  return 1;
}

static void refresh_indicators(void) {
  uint32_t known = 0, linked = 0, targets = 0, pixels = 0, remaining = 0;
  uint32_t sample = DK_TOOL_SAMPLE_OFF;
  if (private_ram && dk_tool_view_v1_is_active(view)) {
    if (sketch_panel.mode == ASSIGN)
      known = destinations(&linked, &targets);
    if (observed.epoch == sketch_panel.epoch && observed.operation &&
        observed.operation == sketch_panel.armed_operation &&
        (observed.phase == DK_LIVE_ARMED || observed.phase == DK_LIVE_RECORDING)) {
      sample = observed.phase == DK_LIVE_ARMED ? DK_TOOL_SAMPLE_ARM : DK_TOOL_SAMPLE_REC;
      dk_live_meter m;
      if (!dk_live_v1_context(service, &m, sizeof m) &&
          m.pattern.context.epoch == observed.epoch && m.operation == observed.operation) {
        if (sample == DK_TOOL_SAMPLE_ARM && m.remaining_steps <= DK_LIVE_MAX_STEPS)
          remaining = m.remaining_steps;
        if (sample == DK_TOOL_SAMPLE_REC && m.total && m.recorded <= m.total &&
            m.total <= UINT32_MAX / 128u)
          pixels = m.recorded * 128u / m.total;
      }
    }
  }
  if (known != indicators.known || targets != indicators.targets ||
      linked != indicators.linked || pixels != indicators.pixels ||
      remaining != indicators.remaining)
    sketch_panel.dirty = 1;
  indicators.known = known;
  indicators.linked = linked;
  indicators.targets = targets;
  indicators.pixels = pixels;
  indicators.remaining = remaining;
  if (write_lights)
    write_lights(view, sample, linked, targets);
}

/* Input is already in the UI task. Request its redraw immediately; relying
 * only on the periodic module tick makes quick key sequences display old state.
 */
static int32_t event(void *arg, const dk_tool_event_v1 *e) {
  int32_t handled = handle_event(arg, e);
  if (sketch_panel.dirty)
    refresh_indicators();
  if (sketch_panel.dirty) {
    sketch_panel.dirty = 0;
    dk_tool_view_v1_invalidate(view);
  }
  return handled;
}

#include "panel-draw.inc"

static const dk_tool_lit_view_v1 descriptor = {
    {DK_TOOL_VIEW_REVISION, "Sketch", &sketch_panel, event, draw, closed}, &write_lights};
int32_t sketch_panel_init(dk_module_ctx *ctx, dk_ui *ui, dk_live_samples *live,
                          const uint32_t *refs, uint32_t capabilities) {
  feedback = ui;
  track_input = capabilities & DK_LIVE_CAP_TRACK_INPUT;
  ext_input = capabilities & DK_LIVE_CAP_EXT_INPUT;
  has_key = capabilities & DK_LIVE_CAP_KEY;
  has_clean = capabilities & DK_LIVE_CAP_CLEAN;
  private_ram = !(capabilities & (DK_LIVE_CAP_EXPORT | DK_LIVE_CAP_PREVIEW));
  has_step = capabilities & DK_LIVE_CAP_STEP;
  has_long_step = has_step && (capabilities & DK_LIVE_CAP_LONG_STEP);
  step_limit = has_step && !has_long_step ? 16 : 0;
  service = live;
  for (uint32_t i = 0; i < SKETCHBOOK_LIVE; ++i)
    buffers[i] = refs[i];
  defaults();
  write_lights = 0;
  int32_t rc = dk_tool_view_v1_open(ctx, &descriptor, sizeof descriptor, &view);
  if (rc == DK_E_CONTRACT)
    rc = dk_tool_view_v1_open(ctx, &descriptor.base, sizeof descriptor.base, &view);
  return rc;
}
void sketch_panel_tick(const dk_live_status_info *s) {
  if (sketch_panel.epoch != s->epoch) {
    if (sketch_panel.epoch)
      close_panel();
#if SKETCHBOOK_RESTORE_TRIAL
    ram.ref = ram.waiting = ram.ticks = ram.occupied = 0;
    disk.revision = 0;
#endif
    key_take = KEY_OFF;
    loading = 0;
    sketch_panel.epoch = s->epoch;
    chord.trk = chord.pending = chord.outside = 0;
    sketch_panel.selected = sketch_panel.song_mode = sketch_panel.clipboard =
        sketch_panel.copy_operation = 0;
    sketch_panel.name_pending = 0;
    sketch_panel.quick_track = sketch_panel.receipt_track = 0;
    sketch_panel.error = 0;
    defaults();
    sketch_panel.dirty = 1;
    ++sketch_panel.name_serial;
  }
  if (key_take != KEY_OFF && s->operation >= sketch_panel.armed_operation &&
      (s->operation != sketch_panel.armed_operation ||
       (s->phase != DK_LIVE_ARMED && s->phase != DK_LIVE_RECORDING)))
    key_take = KEY_OFF;
  if (track_input && dk_tool_view_v1_is_open(view)) {
    dk_live_record_state gate = {0};
    if (!dk_live_v1_context(service, &gate, sizeof gate) && gate.waiting != loading) {
      if (!gate.waiting && sketch_panel.error == DK_LIVE_E_RESERVED && !s->phase)
        result(0);
      loading = gate.waiting;
      sketch_panel.dirty = 1;
    }
  }
  if (sketch_panel.copy_operation) {
    if (s->epoch != sketch_panel.copy_epoch ||
        s->operation > sketch_panel.copy_operation)
      sketch_panel.copy_operation = 0;
    else if (s->operation == sketch_panel.copy_operation &&
             s->phase == DK_LIVE_IDLE) {
      if (s->result == DK_LIVE_DONE && (s->completed_ref & DK_LIVE_FROZEN))
        sketch_panel.clipboard = s->completed_ref;
      sketch_panel.copy_operation = 0;
    }
  }
  if (s->result != observed.result &&
      (s->result < 0 || sketch_panel.error == DK_LIVE_E_DRAINING))
    result(s->result);
  if (observed.export_busy && !s->export_busy)
    result(s->export_result);
  if (observed.preview_busy && !s->preview_busy)
    result(s->preview_result);
  int changed = s->phase != observed.phase ||
                s->publications != observed.publications ||
                s->export_busy != observed.export_busy ||
                s->export_bytes != observed.export_bytes ||
                s->preview_busy != observed.preview_busy;
  observed = *s;
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && (++ram.ticks & 15u) == 0) {
    /* A context query can reopen an owner during Save As. Only poll
     * closed views when a pending action needs cancellation. */
    if (disk.revision && !dk_tool_view_v1_is_open(view) &&
        (sketch_panel.clipboard || sketch_panel.copy_operation || ram.waiting))
      read_save();
    if (ram.waiting || sketch_panel.mode == BOOK)
      read_ram();
    else if (sketch_panel.mode == PANEL && ram_idle(s))
      (void)dk_live_v1_assign(service, sketch_panel.clipboard, DK_LIVE_RECLAIM_RAM);
  }
#endif
  if (dk_tool_view_v1_is_open(view))
    refresh_step_limit();
  if (private_ram && dk_tool_view_v1_is_open(view)) {
    if (sketch_panel.mode == BOOK) {
#if SKETCHBOOK_RESTORE_TRIAL
      read_save();
#endif
      if (sketch_links_read(&book_links, service, sketch_panel.epoch))
        sketch_panel.dirty = 1;
    } else {
      read_track();
      /* Refresh on edits and periodically for changes outside this view.
       * Avoid scanning the entire kit on each progress redraw. */
      if (sketch_panel.mode == PANEL && (changed || sketch_panel.dirty || !(++link_ticks & 15u)) &&
          sketch_links_read(&book_links, service, sketch_panel.epoch))
        sketch_panel.dirty = 1;
    }
  }
  /* Ignore a status sampled just before the key submitted its pin. A single
   * tap is enough even when both keys come up before the DSP confirms it. */
  if (chord.pending && s->operation >= sketch_panel.assign_operation) {
    if (sketch_panel.mode != PANEL || !dk_tool_view_v1_is_active(view) ||
        s->operation != sketch_panel.assign_operation) {
      cancel_placement();
      result(DK_LIVE_E_STALE);
    } else if (s->phase == DK_LIVE_IDLE) {
      for (uint32_t t = 0; t < 16 && chord.pending; ++t) {
        if (!(chord.pending & (1u << t)))
          continue;
        chord.pending &= ~(1u << t);
        commit_assign(t);
        if (!sketch_panel.receipt_track || sketch_panel.error)
          cancel_placement();
      }
    }
  }
  if (chord.outside && sketch_panel.quick_track)
    read_track();
  if (sketch_panel.quick_track && s->operation >= sketch_panel.assign_operation) {
    uint32_t target = sketch_panel.quick_track;
    int outside = chord.outside;
    if (s->operation != sketch_panel.assign_operation ||
        (outside ? dk_tool_view_v1_is_open(view) : !dk_tool_view_v1_is_active(view)) ||
        sketch_panel.mode != PANEL || sketch_panel.track != target ||
        sketch_panel.binding != sketch_panel.quick_binding) {
      cancel_placement();
      result(DK_LIVE_E_STALE);
    } else if (s->phase == DK_LIVE_IDLE && sketch_panel.release_key != DK_TOOL_UP) {
      sketch_panel.quick_track = chord.outside = 0;
      commit_assign(target - 1);
    }
    if (outside && !sketch_panel.quick_track && (sketch_panel.error || !sketch_panel.receipt_track))
      dk_ui_toast(feedback, sketch_panel.error ? reason(sketch_panel.error) : "RETRY SAVE IN SKETCH");
  }
  refresh_indicators();
  if (changed || sketch_panel.dirty) {
    sketch_panel.dirty = 0;
    dk_tool_view_v1_invalidate(view);
  }
}
