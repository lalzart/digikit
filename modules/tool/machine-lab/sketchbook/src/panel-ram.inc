/* Restore trial only. The panel owns the list and confirmation state. */
/* Keep row numbers stable. Only E_EMPTY proves that retirement finished.
 * Refresh frozen rows on entry and occasionally while the list is visible. */
static void read_ram(void) {
  uint32_t mask = 0;
  for (uint32_t i = SKETCHBOOK_LIVE; i < SKETCHBOOK_ROWS; ++i) {
    dk_live_reference_info r;
    int32_t rc = entry(i, &r);
    if (!rc && r.epoch == sketch_panel.epoch)
      mask |= 1u << i;
    else if (rc != DK_LIVE_E_EMPTY)
      mask |= 1u; /* Unknown occupancy, never display it as available. */
    if (ram.waiting && ram.row == i && rc == DK_LIVE_E_LOAD) {
      ram.waiting = ram.ref = 0;
      sketch_panel.error = rc;
      sketch_panel.dirty = 1;
    }
    if (ram.waiting && ram.row == i &&
        (rc == DK_LIVE_E_EMPTY || (!rc && r.reference != ram.ref))) {
      ram.waiting = ram.ref = 0;
      if (sketch_panel.error == RAM_BUSY)
        sketch_panel.error = 0;
      sketch_panel.dirty = 1;
    }
  }
  if (ram.occupied != mask)
    sketch_panel.dirty = 1;
  ram.occupied = mask;
}
static int ram_idle(const dk_live_status_info *s) {
  return s->epoch && s->phase == DK_LIVE_IDLE && !s->preview_busy &&
         !s->export_busy && !sketch_panel.quick_track && !chord.pending && !sketch_panel.copy_operation &&
         !sketch_panel.song_mode && !ram.waiting;
}
/* Confirmation must target the very same frozen identity. The Core is
 * authoritative for kit references, live backing and outstanding readers. */
static int unlinked_take(uint32_t row, const dk_live_reference_info *take) {
  for (unsigned i = 0; i < 16; ++i)
    if (book_links.row[i] == row + 1)
      return 0;
  dk_live_reference_info source;
  return take->epoch == book_links.epoch && take->reference != sketch_panel.clipboard &&
         take->origin < SKETCHBOOK_LIVE && !entry(take->origin, &source) &&
         source.epoch == take->epoch && take->token != source.token;
}
static int offer_release(uint32_t row) {
  dk_live_reference_info take;
  return row >= SKETCHBOOK_LIVE && row < SKETCHBOOK_ROWS &&
         book_links.epoch == sketch_panel.epoch && (ram.occupied & (1u << row)) &&
         !entry(row, &take) && unlinked_take(row, &take);
}
static int32_t release_ram(int confirm) {
  dk_live_status_info s;
  dk_live_reference_info r;
  uint32_t row = sketch_panel.row;
  if (row < SKETCHBOOK_LIVE || row >= SKETCHBOOK_ROWS)
    return RAM_PROTECTED;
  if (dk_live_v1_status(service, &s, sizeof s) || s.epoch != sketch_panel.epoch)
    return DK_LIVE_E_STALE;
  if (!read_save())
    return DK_LIVE_E_STALE;
  if (!ram_idle(&s) || disk.save.phase == DK_LIVE_SAVING ||
      disk.save.phase == DK_LIVE_RESTORING || disk.save.phase == DK_LIVE_SAVE_RETRYABLE)
    return RAM_BUSY;
  int32_t rc = entry(row, &r);
  if (rc == DK_LIVE_E_EMPTY && !confirm)
    return rc;
  if (rc || r.epoch != s.epoch || !r.token || (r.token & DK_LIVE_FROZEN) ||
      r.reference != (DK_LIVE_FROZEN | r.token) ||
      (confirm && (row != ram.row || r.epoch != ram.epoch || r.reference != ram.ref)))
    return DK_LIVE_E_STALE;
  /* A shortcut can arrive before the next redraw, including while the
   * confirmation is open. Never infer NO TRACK from an unreadable kit. */
  sketch_links_read(&book_links, service, s.epoch);
  if (book_links.epoch != s.epoch)
    return DK_LIVE_E_STALE;
  if (!unlinked_take(row, &r))
    return RAM_PROTECTED;
  if (!confirm) {
    ram.row = row;
    ram.ref = r.reference;
    ram.epoch = r.epoch;
    return 0;
  }
  rc = dk_live_v1_assign(service, r.reference, DK_LIVE_RELEASE_RAM);
  ram.waiting = rc == 0;
  return rc == DK_LIVE_E_RESERVED ? RAM_PROTECTED :
         rc == DK_LIVE_E_DRAINING ? RAM_BUSY : rc;
}
