#include "verification_runtime.h"

#include "app.h"

void verification_runtime_reset(AppState* app, int popup_supervisor_index)
{
  if (!app) return;
  app->verification.collect_done = 0;
  app->verification.popup_visible = 0;
  app->verification.popup_supervisor_index = popup_supervisor_index;
  app->verification.popup_meas_count = 0;
  app->verification.popup_pass = 0;
  app->verification.collect_highlight_cycles_left = 0;
}

void verification_runtime_reset_cycle(AppState* app)
{
  if (!app) return;
  app->verification.collect_done = 0;
  app->verification.collect_highlight_cycles_left = 0;
}

void verification_runtime_update_exec(AppState* app, int* skip_batch_shift_update, int* force_reject_sample)
{
  if (!app) return;
  if (skip_batch_shift_update) *skip_batch_shift_update = 0;
  if (force_reject_sample) *force_reject_sample = 0;
  if (app->exec_mode != INSPECTION_EXEC_VERIFICATION) return;

  if (app->verification.collect_highlight_cycles_left > 0) {
    app->verification.collect_highlight_cycles_left -= 1;
  }

  if (app->exec_mode_cycles_left == 5) {
    int vctx = app->exec_mode_supervisor_index;
    if (skip_batch_shift_update) *skip_batch_shift_update = 1;
    if (force_reject_sample) *force_reject_sample = 1;
    if (vctx >= 0 && vctx < MAX_SUPERVISORS) {
      int mcount = g_cfg.recipe.supervisors[vctx].num_meas;
      mcount = clamp_int(mcount, 0, MAX_MEASUREMENTS);
      app->verification.popup_supervisor_index = vctx;
      app->verification.popup_meas_count = mcount;
      app->verification.popup_pass = app->sup_rt[vctx].pass;
      for (int m = 0; m < mcount; ++m) {
        app->verification.popup_meas[m] = app->sup_rt[vctx].meas[m];
      }
      app->verification.collect_done = 1;
      app->verification.collect_highlight_cycles_left = 1;
    }
  }

  if (app->exec_mode_cycles_left > 0) {
    app->exec_mode_cycles_left -= 1;
  }
  if (app->exec_mode_cycles_left <= 0) {
    app->exec_mode = INSPECTION_EXEC_NORMAL;
    app->exec_mode_supervisor_index = -1;
    app->exec_mode_cycles_left = 0;
    if (app->verification.collect_done) {
      app->verification.popup_visible = 1;
    }
  }
}
