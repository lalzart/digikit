/* Sketch's controls and preferences. Firmware ownership is behind the SDK. */
#include "panel.h"
#include <dk/core/module.h>
#include <dk/core/status.h>
#include <dk/platform/live_samples.h>
#include <dk/platform/ui.h>

static dk_live_samples *live;
static dk_ui *ui;

static int32_t init(dk_module_ctx *ctx) {
  int32_t rc = dk_ui_open(ctx, &ui);
  if (rc < 0)
    return rc;
  rc = dk_live_v1_open(ctx, &live);
  if (rc < 0)
    return rc;
  dk_live_capabilities_info capabilities;
  rc = dk_live_v1_capabilities(live, &capabilities, sizeof capabilities);
  if (rc < 0)
    return rc;
  const uint32_t required = DK_LIVE_CAP_RECORD | DK_LIVE_CAP_FREEZE |
                            DK_LIVE_CAP_ASSIGN;
  if (capabilities.revision != DK_LIVE_API_REVISION ||
      (capabilities.features & required) != required ||
      !sketchbook_capacity(&capabilities) || !capabilities.source_count ||
      capabilities.source_count > 0x7fffffffu || !capabilities.channel_count ||
      capabilities.channel_count > 0x7fffffffu ||
      capabilities.length_count <= 4 || capabilities.length_count > 8)
    return DK_E_CONTRACT;
  uint32_t buffers[SKETCHBOOK_LIVE];
  for (uint32_t i = 0; i < SKETCHBOOK_LIVE; ++i) {
    rc = dk_live_v1_create(live);
    if (rc <= 0)
      return rc;
    buffers[i] = (uint32_t)rc;
  }
  rc = dk_live_v1_src_aliases(live);
  if (rc < 0)
    return rc;
  return sketch_panel_init(ctx, ui, live, buffers, capabilities.features);
}

/* One front end owns the selected buffer and recorder settings. */
static void open_panel(void *arg, int32_t value) {
  (void)arg;
  (void)value;
  sketch_panel_show();
}

static void menu(dk_module_ctx *ctx, dk_ui_menu *m) {
  (void)ctx;
  dk_ui_menu_add_action(m, "OPEN SKETCH", open_panel, 0, 0);
#if SKETCHBOOK_RESTORE_TRIAL
  dk_ui_menu_add_text(m, "0.7.0 DEV  /  SAVE TEST");
#else
  dk_ui_menu_add_text(m, "0.7.0 DEV  /  RAM ONLY");
#endif
  dk_ui_menu_add_text(m, "FUNC+SONG  RECORD");
  dk_ui_menu_add_text(m, "YES THEN TRIG  LINK");
  dk_ui_menu_add_text(m, "SONG+TRIG  FREEZE");
  dk_ui_menu_add_text(m, "TRK+SONG  QUICK FREEZE");
  dk_ui_menu_add_text(m, "RIGHT  CLEAN AUDITION");
}

static void tick(dk_module_ctx *ctx) {
  (void)ctx;
  dk_live_status_info status;
  if (dk_live_v1_status(live, &status, sizeof status) == 0)
    sketch_panel_tick(&status);
}

const dk_module_def dk_module = {.init = init, .tick = tick, .menu = menu};
