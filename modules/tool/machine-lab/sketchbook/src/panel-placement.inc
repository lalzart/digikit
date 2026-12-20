/* Assignment, Freeze and Paste share panel.c's selection and hold state. */
/* Freeze admission latches the take independently of the Copy clipboard. */
static void begin_assign(uint32_t index, uint32_t hold) {
  result(0);
  sketch_panel.receipt_track = 0;
  sketch_panel.assign_epoch = sketch_panel.epoch;
  sketch_panel.assign_operation = 0;
  sketch_panel.assign_ref = buffers[index];
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && (!read_save() || disk.save.phase == DK_LIVE_RESTORING ||
                      (hold && disk.save.phase == DK_LIVE_SAVE_RETRYABLE)))
    return;
#endif
  if (hold) {
    dk_live_reference_info source;
    if (result(entry(index, &source)) < 0)
      return;
    if (!source.token || !source.epoch || source.epoch != sketch_panel.epoch) {
      result(source.token ? DK_LIVE_E_STALE : DK_LIVE_E_EMPTY);
      return;
    }
    int32_t rc = result(dk_live_v1_freeze(service, buffers[index]));
    if (rc <= 0)
      return;
    sketch_panel.assign_operation = (uint32_t)rc;
    sketch_panel.assign_epoch = source.epoch;
    sketch_panel.assign_ref = DK_LIVE_FROZEN | source.token;
  }
  sketch_panel.mode = ASSIGN;
}
static void assign_to(uint32_t ref, uint32_t track) {
  sketch_panel.receipt_track = 0;
  if (result(dk_live_v1_assign(service, ref, track)) == 0) {
#if SKETCHBOOK_RESTORE_TRIAL
    track &= ~DK_LIVE_KEEP_TRACK;
#endif
    sketch_panel.receipt_track = track + 1;
    sketch_panel.receipt_ref = ref;
    if (private_ram)
      read_track();
  }
}
static void commit_assign(uint32_t track) {
  sketch_panel.mode = PANEL;
  dk_live_status_info s;
  if (result(dk_live_v1_status(service, &s, sizeof s)) < 0)
    return;
  if (s.epoch != sketch_panel.assign_epoch) {
    result(DK_LIVE_E_STALE);
    return;
  }
  if (sketch_panel.assign_operation) {
    if (s.operation != sketch_panel.assign_operation) {
      result(DK_LIVE_E_STALE);
      return;
    }
    if (s.phase != DK_LIVE_IDLE) {
      sketch_panel.mode = ASSIGN;
      result(DK_LIVE_E_DRAINING);
      return;
    }
    if (s.result != DK_LIVE_DONE || s.completed_ref != sketch_panel.assign_ref) {
      result(s.result < 0 ? s.result : DK_LIVE_E_STALE);
      return;
    }
  }
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && !read_save()) {
    result(DK_LIVE_E_STALE);
    return;
  }
  if (private_ram && sketch_panel.assign_operation) {
    /* An earlier write may have failed while the destination picker was open. */
    if (disk.save.phase == DK_LIVE_SAVE_RETRYABLE) {
      result(0);
      return;
    }
    if ((disk.save.phase >= DK_LIVE_SAVE_READY && disk.save.phase <= DK_LIVE_RESTORED) ||
        disk.save.phase == DK_LIVE_SAVE_PARTIAL)
      track |= DK_LIVE_KEEP_TRACK;
  }
#endif
  assign_to(sketch_panel.assign_ref, track);
#if SKETCHBOOK_FREEZE_EXPORT_TRIAL
  if (private_ram && sketch_panel.assign_operation && sketch_panel.receipt_track &&
      (sketch_panel.receipt_ref & DK_LIVE_FROZEN)) {
    uint32_t token = sketch_panel.receipt_ref & ~DK_LIVE_FROZEN;
    char number[12], path[64];
    dk_text_utoa(number, token);
    dk_text_cat(path, sizeof path, "Sketchbook/Proof-", number);
    result(dk_live_v1_export_take(service, token, s.epoch, path));
  }
#endif
}
/* Quick Freeze uses the track default, even on a step with a sample lock. */
static void quick_freeze(int outside) {
  sketch_panel.receipt_track = 0;
  if (!read_track() || !sketch_panel.binding || sketch_panel.binding > SKETCHBOOK_LIVE) {
    result(sketch_panel.binding > SKETCHBOOK_LIVE ? ALREADY_HELD : NO_LIVE_LINK);
  } else {
    begin_assign(sketch_panel.binding - 1, 1);
    if (sketch_panel.mode == ASSIGN) {
      sketch_panel.mode = PANEL;
      sketch_panel.quick_track = sketch_panel.track;
      sketch_panel.quick_binding = sketch_panel.binding;
      chord.outside = outside;
      return;
    }
  }
  if (outside)
    dk_ui_toast(feedback, sketch_panel.error ? reason(sketch_panel.error) : "RETRY SAVE IN SKETCH");
}

/* Admit one pin on the first destination, never on the hold timer. Other
 * trigs during the same hold share its immutable reference and save. */
static void freeze_to(uint32_t bit) {
  if (sketch_panel.song_mode != SONG_PLACE) {
    uint32_t buffer = sketch_panel.song_buffer;
    sketch_panel.song_mode = SONG_CANCELLED;
    dk_live_reference_info source;
    if (result(entry(buffer, &source)) < 0)
      return;
    if (!chord.token || source.token != chord.token) {
      result(chord.token ? DK_LIVE_E_STALE : DK_LIVE_E_EMPTY);
      return;
    }
    begin_assign(buffer, 1);
    if (sketch_panel.mode != ASSIGN)
      return;
    sketch_panel.mode = PANEL;
    sketch_panel.song_mode = SONG_PLACE;
    chord.chosen = 0;
  }
  chord.pending |= bit & ~chord.chosen;
  chord.chosen |= bit;
  sketch_panel.dirty = 1;
}
static void assign_row(void) {
#if SKETCHBOOK_RESTORE_TRIAL
  if (!read_save() || disk.save.phase == DK_LIVE_RESTORING)
    return;
#endif
  dk_live_reference_info r;
  if (result(entry(sketch_panel.row, &r)) < 0)
    return;
  if (r.epoch != sketch_panel.epoch || !r.reference) {
    result(DK_LIVE_E_STALE);
    return;
  }
  sketch_panel.assign_operation = 0;
  sketch_panel.assign_epoch = r.epoch;
  sketch_panel.assign_ref = r.reference;
  sketch_panel.receipt_track = 0;
  sketch_panel.mode = ASSIGN;
}
static void freeze(uint32_t buffer, uint32_t copy) {
  if (copy) {
    sketch_panel.clipboard = 0;
    sketch_panel.copy_operation = 0;
  }
  dk_live_status_info status;
  if (dk_live_v1_status(service, &status, sizeof(status)) < 0)
    return;
  int32_t rc = result(dk_live_v1_freeze(service, buffers[buffer]));
  if (copy && rc > 0) {
    sketch_panel.copy_operation = (uint32_t)rc;
    sketch_panel.copy_epoch = status.epoch;
  }
}
static void paste(void) {
#if SKETCHBOOK_RESTORE_TRIAL
  if (private_ram && !read_save())
    return;
#endif
  dk_live_context_info context;
  if (sketch_panel.copy_operation)
    result(DK_LIVE_E_DRAINING);
  else if (!sketch_panel.clipboard)
    result(DK_LIVE_E_EMPTY);
  else if (dk_live_v1_context(service, &context, sizeof(context)) == 0)
    assign_to(sketch_panel.clipboard, context.selected_track);
}
