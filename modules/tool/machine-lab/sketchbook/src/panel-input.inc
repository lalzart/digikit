/* Route input through the actions in panel.c. A zero return passes the
 * event through to stock handling. */
static int32_t key(const dk_tool_event_v1 *e) {
  uint32_t k = e->control, press = e->flags & DK_TOOL_DOWN;
  int fresh = (e->flags & (DK_TOOL_DOWN | DK_TOOL_REPEAT)) == DK_TOOL_DOWN;
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && sketch_panel.mode == BOOK && e->scope == DK_TOOL_FOCUSED &&
      fresh && !ram.waiting && ram.ref) {
    if (k == DK_TOOL_YES || k == DK_TOOL_NO) {
      result(k == DK_TOOL_YES ? release_ram(1) : 0);
      if (!ram.waiting)
        ram.ref = 0;
      sketch_panel.release_key = k;
    }
    return 1;
  }
#endif
  if (sketch_panel.quick_track && fresh && !(k == DK_TOOL_SONG && sketch_panel.song_mode)) {
    if (k == DK_TOOL_NO || k == DK_TOOL_SONG || k == DK_TOOL_STOP)
      cancel_placement();
    else
      return !chord.outside; /* Main-screen playing and navigation stay native. */
  }
  if (k == DK_TOOL_SONG) {
    if (!sketch_panel.song_mode) {
      if (!fresh)
        return 0;
      sketch_panel.song_mode = SONG_TAP;
      sketch_panel.song_buffer = sketch_panel.selected;
      if (e->modifiers & DK_TOOL_FUNC) {
        sketch_panel.song_mode = SONG_USED;
        record_toggle(sketch_panel.song_buffer);
      } else if (private_ram && chord.trk && sketch_panel.mode == PANEL) {
        sketch_panel.song_mode = SONG_USED;
        quick_freeze(!e->focused);
      } else if (private_ram && e->focused && sketch_panel.mode == PANEL) {
        dk_live_reference_info source;
        chord.token = entry(sketch_panel.song_buffer, &source) == 0 ? source.token : 0;
        sketch_panel.dirty = 1;
      }
    } else if (!press) {
      uint32_t mode = sketch_panel.song_mode;
      sketch_panel.song_mode = SONG_IDLE;
      sketch_panel.dirty = 1;
      if (mode == SONG_LONG)
        freeze(sketch_panel.song_buffer, 0);
      else if (mode == SONG_TAP) {
        if (dk_tool_view_v1_is_open(view))
          close_panel();
        else
          sketch_panel_show();
      }
    } else if (sketch_panel.song_mode == SONG_TAP && (e->flags & DK_TOOL_HOLD))
      sketch_panel.song_mode = SONG_LONG;
    return 1;
  }
  if (k == DK_TOOL_FUNCTION && fresh &&
      (sketch_panel.song_mode == SONG_TAP || sketch_panel.song_mode == SONG_LONG)) {
    sketch_panel.song_mode = SONG_USED;
    record_toggle(sketch_panel.song_buffer);
    return 1;
  }
  if (e->scope != DK_TOOL_FOCUSED)
    return 0;
  if (sketch_panel.name_pending) {
    if (k == DK_TOOL_YES && !press) {
      sketch_panel.name_pending = 0;
      if (sketch_panel.mode == ACTIONS && sketch_panel.action == 0)
        open_name();
      return 1;
    }
    if (k != DK_TOOL_YES && press)
      sketch_panel.name_pending = 0;
  }
  if (sketch_panel.release_key == k && !press) {
    sketch_panel.release_key = 0;
    return 1;
  }
  if (!fresh)
    return 0;
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && sketch_panel.mode == BOOK && k == DK_TOOL_LEFT &&
      (e->modifiers & DK_TOOL_FUNC)) {
    result(release_ram(0));
    sketch_panel.release_key = k;
    return 1;
  }
  if (private_ram && sketch_panel.mode == PANEL && k == DK_TOOL_RIGHT &&
      (e->modifiers & DK_TOOL_FUNC) && disk.save.phase == DK_LIVE_SAVE_RETRYABLE) {
    /* Retry only the Core's retained work. The current BUF and track can
     * both differ from those selected at the time of the original save. */
    if (read_save() && disk.save.phase == DK_LIVE_SAVE_RETRYABLE) {
      result(dk_live_v1_assign(service, 0, DK_LIVE_RETRY_SAVE));
      read_save();
    }
    sketch_panel.release_key = k;
    return 1;
  }
#endif
  if (has_clean && k == DK_TOOL_RIGHT && !(e->modifiers & DK_TOOL_FUNC) &&
      (sketch_panel.mode == PANEL || sketch_panel.mode == BOOK)) {
    dk_live_status_info s;
    uint32_t ref = reference(sketch_panel.mode == BOOK ? sketch_panel.row : sketch_panel.selected);
    if (result(dk_live_v1_status(service, &s, sizeof s)) == 0)
      result(s.preview_busy ? dk_live_v1_preview_stop(service)
                            : ref ? dk_live_v1_preview(service, ref) : DK_LIVE_E_EMPTY);
    sketch_panel.release_key = k;
    sketch_panel.dirty = 1;
    return 1;
  }
  if (sketch_panel.mode == ASSIGN) {
    if (k == DK_TOOL_NO)
      sketch_panel.mode = PANEL;
    else if (k >= DK_TOOL_TRIG_FIRST && k <= DK_TOOL_TRIG_LAST) {
      commit_assign(k - DK_TOOL_TRIG_FIRST);
    } else
      return 1;
    sketch_panel.release_key = k;
    sketch_panel.dirty = 1;
    return 1;
  }
  if (k == DK_TOOL_NO) {
    if (sketch_panel.mode == PANEL)
      close_panel();
    else if (sketch_panel.mode == ACTIONS)
      sketch_panel.mode = BOOK;
    else {
      dk_live_v1_preview_stop(service);
      sketch_panel.mode = PANEL;
    }
    sketch_panel.dirty = 1;
    return 1;
  }
  if (sketch_panel.mode == PANEL) {
    if (private_ram && k == DK_TOOL_UP && (e->modifiers & DK_TOOL_FUNC)) {
      quick_freeze(0);
      sketch_panel.release_key = k;
    } else if (k == DK_TOOL_DOWN_KEY) {
      result(0);
      sketch_panel.mode = BOOK;
      sketch_panel.row = sketch_panel.selected;
#if SKETCHBOOK_RESTORE_TRIAL
      if (private_ram)
        read_ram();
#endif
      if (private_ram)
        sketch_links_read(&book_links, service, sketch_panel.epoch);
    } else if (k == DK_TOOL_YES) {
      begin_assign(sketch_panel.selected, e->modifiers & DK_TOOL_FUNC);
      sketch_panel.release_key = k;
    } else if (k == DK_TOOL_RECORD && (e->modifiers & DK_TOOL_FUNC)) {
      freeze(sketch_panel.selected, 1);
      sketch_panel.release_key = k;
    } else if (k == DK_TOOL_STOP && (e->modifiers & DK_TOOL_FUNC)) {
      paste();
      sketch_panel.release_key = k;
    } else
      return 0;
  } else if (sketch_panel.mode == BOOK) {
    result(0);
    if (k == DK_TOOL_UP && sketch_panel.row)
      --sketch_panel.row;
    else if (k == DK_TOOL_DOWN_KEY && sketch_panel.row + 1 < SKETCHBOOK_ROWS)
      ++sketch_panel.row;
    else if (k == DK_TOOL_YES) {
#if SKETCHBOOK_RESTORE_TRIAL
      if (private_ram && ram.waiting && ram.row == sketch_panel.row) {
        result(RAM_BUSY);
        return 1;
      }
#endif
      if (private_ram)
        assign_row();
      else {
        sketch_panel.action = 0;
        sketch_panel.mode = ACTIONS;
      }
    } else
      return 0;
  } else if (sketch_panel.mode == ACTIONS) {
    if (k == DK_TOOL_UP && sketch_panel.action)
      --sketch_panel.action;
    else if (k == DK_TOOL_DOWN_KEY && sketch_panel.action < 3)
      ++sketch_panel.action;
    else if (k == DK_TOOL_YES) {
      if (sketch_panel.action == 0)
        sketch_panel.name_pending = 1;
      else if (sketch_panel.action == 1) {
        dk_live_status_info s;
        if (dk_live_v1_status(service, &s, sizeof(s)) == 0)
          result(s.preview_busy ? dk_live_v1_preview_stop(service)
                                : dk_live_v1_preview(
                                      service, reference(sketch_panel.row)));
      } else if (sketch_panel.action == 2)
        result(dk_live_v1_export_cancel(service));
      else
        sketch_panel.mode = BOOK;
    } else
      return 0;
  }
  sketch_panel.dirty = 1;
  return 1;
}
static int32_t handle_event(void *arg, const dk_tool_event_v1 *e) {
  (void)arg;
  if (e->kind == DK_TOOL_ENCODER) {
    /* Encoder A scrolls without changing the capture source. The release
     * prompt retains its exact selection until YES or NO. */
    if (private_ram && sketch_panel.mode == BOOK && e->control == 0) {
#if SKETCHBOOK_RESTORE_TRIAL
      if (ram.ref && !ram.waiting)
        return 1;
#endif
      if (e->delta > 0 && sketch_panel.row + 1 < SKETCHBOOK_ROWS)
        ++sketch_panel.row;
      else if (e->delta < 0 && sketch_panel.row)
        --sketch_panel.row;
      result(0);
      return 1;
    }
    if (sketch_panel.mode != PANEL || e->control > 6 || sketch_panel.quick_track || chord.pending ||
        (private_ram && ((!track_input && e->control == 1) || e->control == 4)))
      return 1;
    sketch_panel.receipt_track = 0;
    result(0);
    uint32_t *p = &sketch_panel.selected, minimum = 0, limit = SKETCHBOOK_LIVE - 1;
    int32_t increment = 1;
    if (e->control) {
      /* The five public config fields are explicitly laid out. */
      dk_live_config *c = &sketch_panel.preferences[sketch_panel.selected];
      switch (e->control) {
      case 1:
        p = &c->source;
        /* Put EXT one turn left of MAIN without renumbering tracks. */
        if (ext_input && (*p == DK_LIVE_SOURCE_EXT ||
                          (*p == SKETCHBOOK_SOURCE_MAIN && e->delta < 0))) {
          *p = e->delta > 0 ? SKETCHBOOK_SOURCE_MAIN : DK_LIVE_SOURCE_EXT;
          sketch_panel.dirty = 1;
          return 1;
        }
        limit = track_input ? 16 : 18;
        break;
      case 2:
        p = &c->channel;
        limit = 3;
        break;
      case 3:
        p = &c->length;
        limit = 7;
        break;
      case 4:
        p = &c->monitor;
        limit = 1;
        break;
      case 5:
        p = &c->start;
        limit = has_key ? DK_LIVE_START_KEY : has_step ? DK_LIVE_START_STEP : DK_LIVE_START_NOW;
        break;
      case 6:
        if (c->start != DK_LIVE_START_STEP)
          return 1;
        refresh_step_limit();
        if (!step_limit)
          return 1;
        p = &sketch_panel.steps[sketch_panel.selected];
        minimum = 1;
        limit = step_limit;
        if (has_long_step && (e->modifiers & DK_TOOL_FUNC))
          increment = 16;
        break;
      }
    }
    int32_t next = (int32_t)*p + (e->delta > 0 ? increment : e->delta < 0 ? -increment : 0);
    *p = next < (int32_t)minimum ? minimum : (uint32_t)next > limit ? limit : (uint32_t)next;
    sketch_panel.dirty = 1;
    return 1;
  }
  if (e->scope == DK_TOOL_ABANDONED) {
    if (e->control == DK_TOOL_UP && !(e->flags & DK_TOOL_DOWN) &&
        sketch_panel.release_key == DK_TOOL_UP) {
      sketch_panel.release_key = 0;
      sketch_panel.quick_track = 0;
    }
    if (e->control == DK_TOOL_SONG && !(e->flags & DK_TOOL_DOWN)) {
      cancel_placement();
      sketch_panel.song_mode = SONG_IDLE;
    }
    if (e->control == DK_TOOL_TRACK)
      chord.trk = 0;
    return 0;
  }
  if (e->scope != DK_TOOL_BACKGROUND)
    return key(e);
  uint32_t k = e->control;
  int fresh = (e->flags & (DK_TOOL_DOWN | DK_TOOL_REPEAT)) == DK_TOOL_DOWN;
  /* Observe TRK without claiming it. Native TRK+TRIG still selects a track.
   * Own both edges of a destination before the normal leave-panel path. */
  if (k == DK_TOOL_TRACK)
    chord.trk = !!(e->flags & DK_TOOL_DOWN);
  if (k >= DK_TOOL_TRIG_FIRST && k <= DK_TOOL_TRIG_LAST) {
    uint32_t bit = 1u << (k - DK_TOOL_TRIG_FIRST);
    if (chord.held_trigs & bit) {
      if (!(e->flags & DK_TOOL_DOWN))
        chord.held_trigs &= ~bit;
      return 1;
    }
    if (fresh && private_ram && e->focused && sketch_panel.mode == PANEL &&
        sketch_panel.song_mode && sketch_panel.song_mode != SONG_USED) {
      chord.held_trigs |= bit;
      if (sketch_panel.song_mode != SONG_CANCELLED)
        freeze_to(bit);
      return 1;
    }
  }
  if (k == DK_TOOL_SONG && (sketch_panel.song_mode == SONG_PLACE ||
                            sketch_panel.song_mode == SONG_CANCELLED))
    return key(e);
  if (fresh && (k == DK_TOOL_NO || k == DK_TOOL_STOP) &&
      (chord.pending || chord.outside || sketch_panel.song_mode == SONG_PLACE ||
       sketch_panel.song_mode == SONG_TAP || sketch_panel.song_mode == SONG_LONG)) {
    cancel_placement();
    if (k == DK_TOOL_NO && e->focused) {
      sketch_panel.release_key = k;
      return 1;
    }
  }
  if (fresh && e->focused && (chord.pending || sketch_panel.song_mode == SONG_PLACE) &&
      k != DK_TOOL_STOP && k != DK_TOOL_PLAY && k != DK_TOOL_TRACK &&
      !(k >= DK_TOOL_TRIG_PAGE && k <= DK_TOOL_LFO) &&
      !(k >= DK_TOOL_TRIG_FIRST && k <= DK_TOOL_TRIG_LAST))
    return 1;
  int shortcut = e->focused && sketch_panel.mode == PANEL &&
                 (k == DK_TOOL_RECORD || k == DK_TOOL_STOP || (private_ram && k == DK_TOOL_UP)) &&
                 (e->modifiers & DK_TOOL_FUNC);
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && e->focused && sketch_panel.mode == BOOK &&
      ((k == DK_TOOL_LEFT && (e->modifiers & DK_TOOL_FUNC)) ||
       (ram.ref && !ram.waiting && (k == DK_TOOL_YES || k == DK_TOOL_NO))))
    shortcut = 1;
  if (private_ram && e->focused && sketch_panel.mode == PANEL && k == DK_TOOL_RIGHT &&
      (e->modifiers & DK_TOOL_FUNC) && disk.save.phase == DK_LIVE_SAVE_RETRYABLE)
    shortcut = 1;
#endif
  if (has_clean && fresh && (k == DK_TOOL_STOP || k == DK_TOOL_PLAY))
    dk_live_v1_preview_stop(service);
  if (fresh && (k == DK_TOOL_NO || k == DK_TOOL_STOP) && !shortcut) {
    dk_live_status_info s;
    if (dk_live_v1_status(service, &s, sizeof(s)) == 0 &&
        s.phase != DK_LIVE_IDLE && result(dk_live_v1_cancel(service)) >= 0)
      key_take = KEY_OFF;
  }
  /* Observe a plain performance key before forwarding it to the native
   * instrument. A destination, selection chord or repeat is not a note. */
  if (key_take == KEY_WAIT && fresh && k >= DK_TOOL_TRIG_FIRST && k <= DK_TOOL_TRIG_LAST &&
      !e->modifiers && !chord.trk && !chord.pending && !sketch_panel.song_mode &&
      sketch_panel.mode == PANEL && !sketch_panel.quick_track) {
    dk_live_key_press hit = {sketch_panel.armed_operation, sketch_panel.epoch};
    int32_t rc = dk_live_v1_record(service, buffers[sketch_panel.operation_buffer], &hit, sizeof hit);
    key_take = rc < 0 ? KEY_OFF : KEY_PLAYING;
    result(rc);
  }
  if (e->focused) {
    if ((has_clean && k == DK_TOOL_RIGHT && !(e->modifiers & DK_TOOL_FUNC)) ||
        sketch_panel.mode == ASSIGN || sketch_panel.release_key == k ||
        shortcut) {
      dk_tool_event_v1 focused = *e;
      focused.scope = DK_TOOL_FOCUSED;
      return key(&focused);
    }
    /* Keep the meter and SAMPLING light visible through a KEY take.
     * Both edges still reach native playback. Page keys can always leave. */
    if (fresh && ((!private_ram && k == DK_TOOL_TRACK) ||
                  (k >= DK_TOOL_TRIG_FIRST && k <= DK_TOOL_TRIG_LAST &&
                   (key_take == KEY_OFF || sketch_panel.mode != PANEL)) ||
                  (k >= DK_TOOL_TRIG_PAGE && k <= DK_TOOL_LFO)))
      close_panel();
  }
  return 0; /* Stock still receives transport and navigation. */
}
