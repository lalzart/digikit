/* OLED rendering. Included by panel.c to keep the UI state private and
 * preserve the loadable module layout. Input and transitions stay in panel.c. */
static void num(char *out, uint32_t cap, const char *prefix, uint32_t n,
                const char *suffix) {
  char number[12];
  dk_text_utoa(number, n);
  dk_text_cat(out, cap, prefix, number);
  dk_text_append(out, cap, dk_text_len(out), suffix);
}
static void row_label(char *out, uint32_t row) {
  dk_live_reference_info r;
  int32_t rc = entry(row, &r);
  int show_links = private_ram && book_links.epoch &&
                   book_links.epoch == sketch_panel.epoch && !rc &&
                   r.epoch == book_links.epoch;
  if (row < SKETCHBOOK_LIVE)
    num(out, 48, "BUF", row + 1, show_links ? (r.token ? " READY" : " EMPTY")
                                          : (!rc && r.token ? " LIVE READY" : " LIVE EMPTY"));
  else {
    num(out, 48, "F", row - SKETCHBOOK_LIVE + 1,
        rc == 0 ? " FROM BUF" : rc == DK_LIVE_E_EMPTY ? " EMPTY" : " UNAVAILABLE");
    if (rc == 0) {
      char n[12];
      dk_text_utoa(n, r.origin + 1);
      dk_text_append(out, 48, dk_text_len(out), n);
    }
  }
  if (show_links)
    sketch_links_append(&book_links, row, r.token, out, 48);
}
static void label(const dk_tool_canvas_v1 *c, int32_t x, int32_t y,
                  const char *text) {
  c->text(x, y, DK_TOOL_LABEL, text);
}
/* The native tool canvas has only small text styles. Draw the fixed
 * nine-pixel title as horizontal runs, without adding a firmware font. */
static void sketch_title(const dk_tool_canvas_v1 *c) {
  static const uint8_t letters[6][9] = {
    {62,127,96,112,62,7,3,127,62}, {99,102,108,120,112,120,108,102,99},
    {127,127,96,96,126,96,96,127,127}, {127,127,28,28,28,28,28,28,28},
    {62,127,99,96,96,96,99,127,62}, {99,99,99,99,127,99,99,99,99}
  };
  for (int l = 0; l < 6; ++l)
    for (int r = 0; r < 9; ++r) {
      unsigned bits = letters[l][r];
      for (int x = 8 + 8 * l; bits; --x, bits >>= 1) {
        if (!(bits & 1)) continue;
        int end = x;
        while (bits & 2) {
          --x;
          bits >>= 1;
        }
        c->fill_rect(x, 61 - r, end, 61 - r, -1);
      }
    }
}

/* A key hint in the unused E cell, never an encoder action. A null key
 * is the two-line FUNC + SONG chord. The rectangle inverts the key text. */
static void key_hint(const dk_tool_canvas_v1 *c, const char *action, const char *key) {
  for (int x = 0; x <= 32; x += 2)
    c->fill_rect(x, 29, x, 29, -1);
  /* Six-letter prompts need the full cell width on the label face. */
  int side = dk_text_len(action) > 5 ? 21 : 29;
  for (int y = 17; y < side; y += 2) {
    c->fill_rect(0, y, 0, y, -1);
    c->fill_rect(32, y, 32, y, -1);
  }
  label(c, 16, 22, action);
  if (key) {
    label(c, 16, 12, key);
    int w = (int)(5 * dk_text_len(key) + 4) / 2;
    c->fill_rect(16 - w, 10, 15 + w, 18, -1);
  } else {
    label(c, 16, 15, "FUNC+");
    label(c, 16, 9, "SONG");
    c->fill_rect(2, 8, 30, 20, -1);
  }
}

static void recorder_header(const dk_tool_canvas_v1 *c, const char *status) {
  sketch_title(c);
  if (private_ram && sketch_panel.track) {
    char track[24], link[16];
    num(track, sizeof track, "T", sketch_panel.track, "");
    uint32_t b = sketch_panel.binding;
    if (b) {
      if (b > SKETCHBOOK_LIVE)
        num(link, sizeof link, " F", b - SKETCHBOOK_LIVE, "");
      else
        num(link, sizeof link, " B", b, "");
      dk_text_append(track, sizeof track, dk_text_len(track), link);
    }
#if SKETCHBOOK_RESTORE_TRIAL
    else if (disk.revision &&
             (disk.save.phase == DK_LIVE_RESTORED || disk.save.phase == DK_LIVE_SAVED) &&
             (disk.save.tracks & (1u << (sketch_panel.track - 1u))))
      dk_text_append(track, sizeof track, dk_text_len(track), " SAV");
#endif
    label(c, 69, 55, track);
  }
  int width = 5 * (int)dk_text_len(status);
  int x = 126 - width;
  if (observed.phase == DK_LIVE_ARMED || observed.phase == DK_LIVE_RECORDING) {
    c->fill_rect(x - 7, 55, x - 5, 59, -1);
    c->fill_rect(x - 8, 56, x - 8, 58, -1);
    c->fill_rect(x - 4, 56, x - 4, 58, -1);
    if (observed.phase == DK_LIVE_ARMED)
      c->fill_rect(x - 7, 56, x - 5, 58, -1);
  }
  label(c, x + width / 2, 55, status);
  if (observed.phase == DK_LIVE_RECORDING && indicators.pixels)
    c->fill_rect(0, 49, (int32_t)indicators.pixels - 1, 50, -1);
}

static void recorder_links(const dk_tool_canvas_v1 *c, int step) {
  char links[24] = {0};
  int known = book_links.epoch && book_links.epoch == sketch_panel.epoch;
  if (known)
    sketch_links_append(&book_links, sketch_panel.selected, 0, links, sizeof links);
  const char *value = !known ? "?" : links[0] ? links + 1 : "--";
  if (step) {
    unsigned count = 0;
    if (links[0])
      for (unsigned t = 0; t < 16; ++t)
        count += book_links.row[t] == sketch_panel.selected + 1;
    if (count > 1) {
      num(links, sizeof links, "", count, "");
      value = links;
    }
  }
  int x = step ? 112 : 96;
  c->text(x, 20, DK_TOOL_VALUE, value);
  label(c, x, 10, "LINKS");
}

static void draw(void *arg, const dk_tool_canvas_v1 *c) {
  (void)arg;
  char text[64];
  if (sketch_panel.mode == PANEL) {
    const dk_live_config *p = &sketch_panel.preferences[sketch_panel.selected];
    dk_live_reference_info row;
    int ready = !observed.phase && !loading && entry(sketch_panel.selected, &row) == 0 && row.token;
    const char *status = ready ? "READY" : "EMPTY";
    if (observed.phase) {
      int other = sketch_panel.operation_buffer != sketch_panel.selected;
      status = observed.phase == DK_LIVE_ARMED ? (other ? " ARM" : "ARMED") :
               observed.phase == DK_LIVE_RECORDING ? (other ? " REC" : "REC") :
               observed.phase == DK_LIVE_DRAINING ? "CANCEL" : "FINISH";
      if (other && status[0] == ' ') {
        num(text, sizeof text, "B", sketch_panel.operation_buffer + 1, status);
        status = text;
      }
    } else if (has_clean && observed.preview_busy)
      status = "CLEAN";
    else if (observed.export_busy)
      status = "SAVE";
    else if (loading)
      status = "WAIT";
    recorder_header(c, status);
    num(text, sizeof(text), "", sketch_panel.selected + 1, "");
    c->text(16, 41, DK_TOOL_VALUE, text);
    label(c, 16, 32, "BUF");
    if (dk_live_v1_choice(service, DK_LIVE_CHOICE_SOURCE, p->source, text,
                          sizeof(text)) < 0)
      dk_text_copy(text, sizeof(text), "?");
    c->text(48, 41, DK_TOOL_VALUE, text);
    label(c, 48, 32, "SRC");
    if (track_input && p->channel == 3)
      dk_text_copy(text, sizeof(text), "MONO");
    else if (track_input && !p->channel)
      dk_text_copy(text, sizeof(text), "L R");
    else if (dk_live_v1_choice(service, DK_LIVE_CHOICE_CHANNEL, p->channel, text,
                               sizeof(text)) < 0)
      dk_text_copy(text, sizeof(text), "?");
    c->text(80, 41, DK_TOOL_VALUE, text);
    label(c, 80, 32, "CHAN");
    num(text, sizeof(text), "", 1u << p->length, "");
    c->text(112, 41, DK_TOOL_VALUE, text);
    label(c, 112, 32, "LEN");
    if (private_ram) {
      int busy = loading || chord.pending || sketch_panel.quick_track;
#if SKETCHBOOK_RESTORE_TRIAL
      busy |= disk.save.phase == DK_LIVE_RESTORING || disk.save.phase == DK_LIVE_SAVE_FAILED ||
              disk.save.phase == DK_LIVE_SAVE_RETRYABLE;
#endif
      if (observed.phase == DK_LIVE_RECORDING)
        key_hint(c, "END", 0);
      else if (observed.phase == DK_LIVE_ARMED) {
        if (key_take == KEY_WAIT) key_hint(c, "PLAY", "TRIG");
        else key_hint(c, "CANCEL", "NO");
      } else if (observed.phase || busy)
        label(c, 16, 16, "...");
      else if (observed.preview_busy)
        key_hint(c, "STOP", "RIGHT");
      else if (ready && (sketch_panel.song_mode == SONG_TAP || sketch_panel.song_mode == SONG_LONG))
        key_hint(c, "FREEZE", "TRIG");
      else if (ready)
        key_hint(c, "LINK", "YES");
      else
        key_hint(c, p->start == DK_LIVE_START_NOW ? "REC" :
                    p->start == DK_LIVE_START_BAR ? "START" : "ARM", 0);
    } else {
      c->text(16, 20, DK_TOOL_VALUE, p->monitor ? "ON" : "OFF");
      label(c, 16, 10, "MON");
    }
    c->text(48, 20, DK_TOOL_VALUE, p->start == DK_LIVE_START_KEY ? "KEY" :
            p->start == DK_LIVE_START_STEP ? "STEP" : p->start ? "NOW" : "BAR");
    label(c, 48, 10, "START");
    if (p->start == DK_LIVE_START_STEP) {
      char number[12];
      dk_text_utoa(number, sketch_panel.steps[sketch_panel.selected]);
      label(c, 80, 10, "STEP");
      c->text(80, 20, DK_TOOL_VALUE, step_limit ? number : "--");
    }
    if (private_ram)
      recorder_links(c, p->start == DK_LIVE_START_STEP);
    else if (observed.export_busy) {
      num(text, sizeof text, "", observed.export_bytes / 1024, "K");
      label(c, 112, 20, text);
    }
#if SKETCHBOOK_RESTORE_TRIAL
    /* A failed export also sets the ordinary error field. Keep the recovery
     * gesture visible until the pending save drains or is superseded. */
    if (disk.save.phase == DK_LIVE_SAVE_RETRYABLE)
      label(c, 64, 1, "RETRY SAVE FUNC+RIGHT");
    else if (disk.save.phase == DK_LIVE_SAVE_FAILED)
      label(c, 64, 1, "STORAGE ERROR");
    else if (loading && disk.save.phase == DK_LIVE_SAVE_RAM_ONLY)
      label(c, 64, 1, "SAVE PROJECT AS");
    else if (disk.save.phase == DK_LIVE_RESTORING)
      label(c, 64, 1, "RESTORING TAKES");
    else
#endif
    if (loading && !observed.phase && !observed.preview_busy &&
        (!sketch_panel.error || sketch_panel.error == DK_LIVE_E_RESERVED)) {
      label(c, 64, 1, loading == DK_LIVE_WAIT_SAMPLES ? "LOADING SAMPLES" : "LOADING PROJECT");
    } else if (sketch_panel.error) {
      label(c, 64, 1, reason(sketch_panel.error));
    } else if (chord.pending) {
      label(c, 64, 1, "FREEZING  NO:CANCEL");
    } else if (private_ram && (sketch_panel.song_mode == SONG_TAP ||
                              sketch_panel.song_mode == SONG_LONG)) {
      num(text, sizeof text, "BUF ", sketch_panel.song_buffer + 1,
          ready ? "  TRIG:FREEZE" : "  NOT READY");
      label(c, 64, 1, text);
#if SKETCHBOOK_RESTORE_TRIAL
    } else if (disk.save.phase == DK_LIVE_SAVING) {
      label(c, 64, 1, "SAVING TAKE");
    } else if (disk.save.phase == DK_LIVE_SAVE_PARTIAL && (disk.save.frames & 0xffffu)) {
      uint32_t i = 0;
      while (!(disk.save.frames & (1u << i)))
        ++i;
      num(text, sizeof text, "T", i + 1,
          disk.save.error == DK_E_NOFILE ? " FILE MISSING" :
          disk.save.error == DK_LIVE_E_STALE ? " TRACK CHANGED" : " NOT RESTORED");
      if (disk.save.frames & (disk.save.frames - 1u))
        dk_text_append(text, sizeof text, dk_text_len(text), " +MORE");
      label(c, 64, 1, text);
    } else if (disk.save.phase == DK_LIVE_SAVE_RAM_ONLY &&
               !sketch_panel.quick_track && !observed.phase) {
      label(c, 64, 1, "RAM ONLY THIS PROJECT");
#endif
    } else if (sketch_panel.quick_track) {
      num(text, sizeof text, "FREEZING T", sketch_panel.quick_track, "");
      label(c, 64, 1, text);
    } else if (observed.phase == DK_LIVE_ARMED && key_take == KEY_WAIT) {
      label(c, 64, 1, "NO:CANCEL");
    } else if (observed.phase == DK_LIVE_ARMED && indicators.remaining) {
      num(text, sizeof text, "BUF ", sketch_panel.operation_buffer + 1, "  IN ");
      char count[12];
      dk_text_utoa(count, indicators.remaining);
      dk_text_append(text, sizeof text, dk_text_len(text), count);
      dk_text_append(text, sizeof text, dk_text_len(text), indicators.remaining == 1 ? " STEP" : " STEPS");
      label(c, 64, 1, text);
    } else if (observed.phase == DK_LIVE_ARMED && sketch_panel.armed_step &&
               observed.operation == sketch_panel.armed_operation) {
      num(text, sizeof text, "ARMED BUF ", sketch_panel.operation_buffer + 1, " STEP ");
      char number[12];
      dk_text_utoa(number, sketch_panel.armed_step);
      dk_text_append(text, sizeof text, dk_text_len(text), number);
      label(c, 64, 1, text);
    } else {
      if (observed.phase == DK_LIVE_RECORDING)
        label(c, 64, 1, private_ram ? "NO:CANCEL" : "FUNC+SONG:END NO:CANCEL");
      else if (observed.phase == DK_LIVE_ARMED)
        label(c, 64, 1, "WAITING FOR CUE");
      else if (!observed.phase && private_ram && !observed.preview_busy)
        label(c, 64, 1, ready && has_clean ? "RIGHT:HEAR  DOWN:TAKES" :
                         ready ? "DOWN:TAKES" : "YES:LINK  DOWN:TAKES");
      else if (!private_ram)
        label(c, 64, 1, "YES:ASSIGN  DOWN:TAKES");
    }
  } else if (sketch_panel.mode == BOOK) {
    uint32_t total = SKETCHBOOK_ROWS;
#if SKETCHBOOK_RESTORE_TRIAL
    if (private_ram && ram.ref && !ram.waiting) {
      num(text, sizeof text, "FREE F", ram.row - SKETCHBOOK_LIVE + 1, " FROM RAM?");
      label(c, 64, 56, text);
      c->fill_rect(0, 54, 127, 63, -1);
      label(c, 64, 36, "UNSAVED AUDIO IS LOST");
      label(c, 64, 22, "SAVED FILES ARE KEPT");
      label(c, 64, 1, "YES:FREE  NO:CANCEL");
      ++sketch_panel.draws;
      return;
    }
    if (private_ram) {
      uint32_t count = 0;
      for (uint32_t i = SKETCHBOOK_LIVE; i < SKETCHBOOK_ROWS; ++i)
        count += (ram.occupied >> i) & 1u;
      if (ram.occupied & 1u)
        dk_text_copy(text, sizeof text, "RAM  FROZEN ?/");
      else
        num(text, sizeof text, "RAM  FROZEN ", count, "/");
      total = SKETCHBOOK_FROZEN;
    } else
#endif
      num(text, sizeof text, "SKETCHBOOK RAM ", sketch_panel.row + 1, "/");
    char denominator[12];
    dk_text_utoa(denominator, total);
    dk_text_append(text, sizeof text, dk_text_len(text), denominator);
    label(c, 64, 56, text);
    c->fill_rect(0, 54, 127, 63, -1);
    uint32_t first = sketch_panel.row / 5 * 5;
    for (uint32_t i = 0; i < 5 && first + i < SKETCHBOOK_ROWS; ++i) {
      row_label(text, first + i);
      label(c, 64, 44 - (int32_t)i * 8, text);
      if (first + i == sketch_panel.row)
        c->fill_rect(0, 42 - (int32_t)i * 8, 127, 49 - (int32_t)i * 8, -1);
    }
    if (private_ram) {
#if SKETCHBOOK_RESTORE_TRIAL
      if (ram.waiting) {
        num(text, sizeof text, "RELEASING F", ram.row - SKETCHBOOK_LIVE + 1, "");
        label(c, 64, 1, text);
      } else if (!sketch_panel.error && offer_release(sketch_panel.row))
        label(c, 64, 1, "YES:USE FUNC+LEFT:FREE");
      else
#endif
        label(c, 64, 1, sketch_panel.error ? reason(sketch_panel.error)
                                           : "YES:ASSIGN  NO:BACK");
      ++sketch_panel.draws;
      return;
    }
    dk_live_take_info take;
    int saved = dk_live_v1_info(service, reference(sketch_panel.row), &take,
                                sizeof(take)) == 0 &&
                take.exported;
    label(c, 64, 1,
          sketch_panel.error     ? reason(sketch_panel.error)
          : observed.export_busy ? "EXPORT RUNS  YES:ACTIONS"
          : saved                ? "EXPORTED  YES:ACTIONS"
                                 : "RAM ONLY  YES:ACTIONS");
  } else if (sketch_panel.mode == ACTIONS) {
    row_label(text, sketch_panel.row);
    label(c, 64, 56, text);
    c->fill_rect(0, 54, 127, 63, -1);
    const char *names[4] = {"Save to +Drive",
                            observed.preview_busy ? "Stop preview" : "Preview",
                            "Cancel export", "Back"};
    for (uint32_t i = 0; i < 4; ++i) {
      label(c, 64, 44 - (int32_t)i * 9, names[i]);
      if (i == sketch_panel.action)
        c->fill_rect(0, 42 - (int32_t)i * 9, 127, 49 - (int32_t)i * 9, -1);
    }
    label(c, 64, 1,
          sketch_panel.error ? reason(sketch_panel.error)
                             : "YES:SELECT NO:BACK");
  } else {
    if (sketch_panel.assign_ref & DK_LIVE_FROZEN)
      label(c, 64, 56, sketch_panel.assign_operation ? "FREEZE TO TRACK" : "ASSIGN FROZEN TAKE");
    else {
      num(text, sizeof text, "ASSIGN BUF ", sketch_panel.assign_ref, "");
      label(c, 64, 56, text);
    }
    c->fill_rect(0, 54, 127, 63, -1);
    if (indicators.known) {
      for (unsigned i = 0; i < 16; ++i) {
        int32_t x = 8 + (i % 8) * 16, y = i < 8 ? 37 : 19;
        dk_text_utoa(text, i + 1);
        label(c, x, y, indicators.targets & (1u << i) ? text : "-");
        if (indicators.linked & (1u << i))
          c->fill_rect(x - 7, y - 3, x + 6, y + 7, -1);
      }
    } else {
      label(c, 64, 36, "PRESS TRIG 1-16");
      label(c, 64, 22, "TO CHOOSE A TRACK");
    }
    label(c, 64, 1, sketch_panel.error ? reason(sketch_panel.error)
                     : indicators.known ? "TRIG:ASSIGN  NO:CANCEL" : "NO:CANCEL");
  }
  ++sketch_panel.draws;
}
