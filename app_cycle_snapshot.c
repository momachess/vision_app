#include "app_cycle_snapshot.h"

#include "app.h"
#include "app_gauge.h"

static double avg_acq_ms_from_cam_image_locked(const AppState* app)
{
  double sum = 0.0;
  int n = 0;
  if (!app) return 0.0;
  for (int i = 0; i < app->camera_count && i < MAX_CAMERAS; ++i) {
    sum += app->cam_image[i].last_acq_ms;
    n++;
  }
  if (n <= 0) return 0.0;
  return sum / (double)n;
}

static double abs_diff(double a, double b)
{
  double d = a - b;
  return (d < 0.0) ? -d : d;
}

void app_cycle_snapshot_init(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->cycle_snapshot_lock);
  ZeroMemory(app->cycle_snapshot, sizeof(app->cycle_snapshot));
  app->cycle_snapshot_front = 0;
  LeaveCriticalSection(&app->cycle_snapshot_lock);
}

void app_cycle_snapshot_fill_from_locked_state(const AppState* app, AppCycleSnapshot* snapshot)
{
  const GaugeRuntimeState* gauges = NULL;
  if (!app || !snapshot) return;
  ZeroMemory(snapshot, sizeof(*snapshot));

  snapshot->total_cycles = app->total_cycles;
  snapshot->total_pass = app->total_pass;
  snapshot->total_fail = app->total_fail;
  snapshot->batch_cycles = app->batch.cycles;
  snapshot->batch_pass = app->batch.pass;
  snapshot->batch_fail = app->batch.fail;
  snapshot->shift_cycles = app->shift.cycles;
  snapshot->shift_pass = app->shift.pass;
  snapshot->shift_fail = app->shift.fail;
  snapshot->last_part_interval_ms = app->last_part_interval_ms;
  snapshot->last_cycle_elapsed_ms = app->last_cycle_elapsed_ms;
  snapshot->avg_cycle_elapsed_ms = app->avg_cycle_elapsed_ms;
  snapshot->machine_position = app->machine_position;
  snapshot->exec_mode = (int)app->exec_mode;
  snapshot->exec_mode_cycles_left = app->exec_mode_cycles_left;
  snapshot->exec_mode_supervisor_index = app->exec_mode_supervisor_index;
  snapshot->verification_collect_highlight = (app->verification.collect_highlight_cycles_left > 0) ? 1 : 0;
  snapshot->batch_open = app->batch.open;
  snapshot->batch_suspended = app->batch.suspended;
  snapshot->shift_current = app->shift.current;
  snapshot->shift_suspended = app->shift.suspended;
  WSTR_COPY(snapshot->batch_code, app->batch_certificate.batch_code);
  WSTR_COPY(snapshot->recipe_code, app->batch_certificate.recipe_code);

  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    snapshot->batch_ctx_pass[c] = app->batch.ctx_pass[c];
    snapshot->batch_ctx_fail[c] = app->batch.ctx_fail[c];
    snapshot->shift_ctx_cycles[c] = app->shift_report.ctx_cycles[c];
    snapshot->shift_ctx_pass[c] = app->shift_report.ctx_pass[c];
    snapshot->shift_ctx_fail[c] = app->shift_report.ctx_fail[c];

    snapshot->supervisors[c].position_1based = app->sup_rt[c].position_1based;
    if (snapshot->supervisors[c].position_1based <= 0) {
      snapshot->supervisors[c].position_1based =
        resolve_position_1based_from_base_and_offset(app->machine_position,
                                                     g_cfg.config.supervisors[c].position_offset,
                                                     g_cfg.config.machine_positions);
    }

    snapshot->supervisors[c].has_result = app->sup_rt[c].has_result;
    snapshot->supervisors[c].pass = app->sup_rt[c].pass;
    snapshot->supervisors[c].ref_valid = app->sup_rt[c].ref.valid;
    snapshot->supervisors[c].ref_x = app->sup_rt[c].ref.x;
    snapshot->supervisors[c].ref_y = app->sup_rt[c].ref.y;
    snapshot->supervisors[c].ref_lr_roi_valid = app->sup_rt[c].ref.lr_roi_valid;
    snapshot->supervisors[c].ref_lr_roi.x = app->sup_rt[c].ref.lr_roi.x;
    snapshot->supervisors[c].ref_lr_roi.y = app->sup_rt[c].ref.lr_roi.y;
    snapshot->supervisors[c].ref_lr_roi.w = app->sup_rt[c].ref.lr_roi.w;
    snapshot->supervisors[c].ref_lr_roi.h = app->sup_rt[c].ref.lr_roi.h;
    snapshot->supervisors[c].ref_bottom_roi_valid = app->sup_rt[c].ref.bottom_roi_valid;
    snapshot->supervisors[c].ref_bottom_roi.x = app->sup_rt[c].ref.bottom_roi.x;
    snapshot->supervisors[c].ref_bottom_roi.y = app->sup_rt[c].ref.bottom_roi.y;
    snapshot->supervisors[c].ref_bottom_roi.w = app->sup_rt[c].ref.bottom_roi.w;
    snapshot->supervisors[c].ref_bottom_roi.h = app->sup_rt[c].ref.bottom_roi.h;
    snapshot->supervisors[c].inspect_ms = app->sup_rt[c].inspect_ms;
    memcpy(snapshot->supervisors[c].meas, app->sup_rt[c].meas, sizeof(snapshot->supervisors[c].meas));
  }

  {
    int n = 0;
    for (int i = 0; i < app->camera_count && i < MAX_CAMERAS; ++i) {
      snapshot->avg_acq_ms += app->cam_image[i].last_acq_ms;
      snapshot->avg_acq_fps += app->cam_image[i].last_frame_rate_fps;
      snapshot->cam_acq_fps[i] = app->cam_image[i].last_frame_rate_fps;
      snapshot->avg_cam_rpm += app->cam_image[i].last_rpm;
      snapshot->cam_rpm[i] = app->cam_image[i].last_rpm;
      n++;
    }
    if (n > 0) {
      snapshot->avg_acq_ms /= (double)n;
      snapshot->avg_acq_fps /= (double)n;
      snapshot->avg_cam_rpm /= (double)n;
    }
  }
  {
    int n = 0;
    int sup_count = clamp_int(g_cfg.config.num_supervisors, 0, MAX_SUPERVISORS);
    for (int i = 0; i < sup_count; ++i) {
      if (app->sup_rt[i].has_result) {
        snapshot->avg_insp_ms += app->sup_rt[i].inspect_ms;
        n++;
      }
    }
    if (n > 0) snapshot->avg_insp_ms /= (double)n;
  }

  gauges = app_gauge_runtime_states_const(app);
  if (gauges) {
    memcpy(snapshot->gauges, gauges, sizeof(snapshot->gauges));
  }
}

void app_cycle_snapshot_publish_prebuilt(AppState* app, const AppCycleSnapshot* snapshot)
{
  LONG front = 0;
  LONG back = 0;
  AppCycleSnapshot* out = NULL;
  if (!app) return;

  EnterCriticalSection(&app->cycle_snapshot_lock);
  front = app->cycle_snapshot_front;
  back = (front == 0) ? 1 : 0;
  out = &app->cycle_snapshot[back];
  if (snapshot) {
    memcpy(out, snapshot, sizeof(*out));
  } else {
    ZeroMemory(out, sizeof(*out));
  }
  InterlockedExchange(&app->cycle_snapshot_front, back);
  LeaveCriticalSection(&app->cycle_snapshot_lock);
}

void app_cycle_snapshot_publish(AppState* app)
{
  AppCycleSnapshot next = {0};
  if (!app) return;

  EnterCriticalSection(&app->status_lock);
  app_cycle_snapshot_fill_from_locked_state(app, &next);
  {
    const double expected_avg_acq_ms = avg_acq_ms_from_cam_image_locked(app);
    if (abs_diff(next.avg_acq_ms, expected_avg_acq_ms) > 1e-9) {
      log_errorf(L"Snapshot avg_acq_ms source mismatch in UI path: expected(cam_image)=%lf actual=%lf",
                 expected_avg_acq_ms,
                 next.avg_acq_ms);
    }
  }
  LeaveCriticalSection(&app->status_lock);
  app_cycle_snapshot_publish_prebuilt(app, &next);
}

const AppCycleSnapshot* app_cycle_snapshot_get(const AppState* app)
{
  LONG idx = 0;
  if (!app) return NULL;
  idx = InterlockedCompareExchange((volatile LONG*)&app->cycle_snapshot_front, 0, 0);
  if (idx < 0 || idx > 1) idx = 0;
  return &app->cycle_snapshot[idx];
}

