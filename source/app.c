#include "app.h"
#include "config.h"
#include "calibration_runtime.h"
#include "camera.h"
#include "plc.h"
#include "inspection_context.h"
#include "batch.h"
#include "batch_certificate.h"
#include "shift.h"
#include "shift_report.h"
#include "app_gauge.h"
#include "app_cycle_snapshot.h"
#include "thread_runtime.h"
#include "recording_runtime.h"
#include <stdlib.h>

AppConfig g_cfg;

static double qpc_ms_since(LARGE_INTEGER start, LARGE_INTEGER end, LARGE_INTEGER freq)
{
  return (double)(end.QuadPart - start.QuadPart) * 1000.0 / (double)freq.QuadPart;
}

static double camera_compute_frame_rate_fps(int frame_count, double acq_ms, double rpm)
{
  const double degrees_per_frame = 22.5;
  const double ideal_fps = 20.0;
  const double full_turn_deg = 360.0;
  if (rpm > 0.0) {
    const double base_anchor_rpm = ideal_fps * (degrees_per_frame / full_turn_deg) * 60000.0; // 75 RPM
    double k_real = rpm / base_anchor_rpm;
    int k = (int)(k_real + 0.5);
    if (k < 1) k = 1;
    // Mirror-unique constraint: opposite angles are equivalent, so prefer odd k anchors.
    // For 16 angular slots and mirrored classes (mod 8), odd k gives full unique traversal.
    if ((k % 2) == 0) {
      int lo = (k > 1) ? (k - 1) : 1;
      int hi = k + 1;
      double dlo = k_real - (double)lo;
      double dhi = (double)hi - k_real;
      if (dlo < 0.0) dlo = -dlo;
      if (dhi < 0.0) dhi = -dhi;
      k = (dlo <= dhi) ? lo : hi;
    }
    if (k < 1) k = 1;
    {
      double effective_step_deg = degrees_per_frame * (double)k;
      if (effective_step_deg > 0.0) {
        double fps = (rpm * 6.0) / effective_step_deg;
        if (fps > 0.0) return fps;
      }
    }
  }
  if (frame_count <= 0 || acq_ms <= 0.0) return 0.0;
  return ((double)frame_count * 1000.0) / acq_ms;
}

int app_set_image_recording(AppState* app, int enabled)
{
  return recording_runtime_set_enabled(app, enabled);
}

int app_is_image_recording(const AppState* app)
{
  return recording_runtime_is_enabled(app);
}


static void init_camera_configs(CameraConfig* cfgs, int* count)
{
  int n = g_cfg.config.num_cameras;
  n = clamp_int(n, 1, MAX_CAMERAS);

  for (int i = 0; i < n; ++i) {
    if (g_cfg.config.cameras[i].serial[0] != L'\0') {
      _snwprintf_s(cfgs[i].serial, sizeof(cfgs[i].serial) / sizeof(wchar_t), _TRUNCATE, L"%s", g_cfg.config.cameras[i].serial);
    } else {
      _snwprintf_s(cfgs[i].serial, sizeof(cfgs[i].serial) / sizeof(wchar_t), _TRUNCATE, L"CAM%d", i + 1);
    }
    cfgs[i].width = g_cfg.config.cameras[i].width;
    cfgs[i].height = g_cfg.config.cameras[i].height;
    cfgs[i].frames_per_image = g_cfg.config.cameras[i].frames_per_image;
    _snwprintf_s(cfgs[i].folder, sizeof(cfgs[i].folder) / sizeof(wchar_t),
                _TRUNCATE, L"%s\\cam%d", g_cfg.config.sim_image_folder, i + 1);
  }

  *count = n;
}

static void refresh_supervisor_camera_bindings(AppState* app)
{
  int sup_count = 0;
  int cam_count = 0;
  if (!app) return;

  sup_count = clamp_int(g_cfg.config.num_supervisors, 0, MAX_SUPERVISORS);
  cam_count = clamp_int(app->camera_count, 0, MAX_CAMERAS);

  app->supervisor_camera_count = 0;
  app->supervisor_camera_ready = 1;
  for (int i = 0; i < MAX_SUPERVISORS; ++i) {
    app->supervisor_to_camera[i] = -1;
  }

  for (int s = 0; s < sup_count; ++s) {
    const wchar_t* serial = g_cfg.config.supervisors[s].camera_serial;
    int cam_idx = -1;

    if (serial && serial[0] != L'\0') {
      for (int c = 0; c < cam_count; ++c) {
        if (_wcsicmp(app->cam_cfgs[c].serial, serial) == 0) {
          cam_idx = c;
          break;
        }
      }
    }

    app->supervisor_to_camera[s] = cam_idx;
    if (cam_idx >= 0 && cam_idx < cam_count) {
      int k = app->supervisor_camera_count;
      app->supervisor_camera[k].supervisor_index = s;
      app->supervisor_camera[k].camera_index = cam_idx;
      app->supervisor_camera[k].camera_cfg = &app->cam_cfgs[cam_idx];
      app->supervisor_camera[k].camera_image = &app->cam_image[cam_idx];
      app->supervisor_camera[k].render_frame_view = &app->render_frame_view[cam_idx];
      app->supervisor_camera[k].display_frame = &app->display_frame[cam_idx];
      app->supervisor_camera_count += 1;
    }
  }
}

int app_resolve_supervisor_camera_index(const AppState* app, int ctx_index)
{
  AppState* mutable_app = (AppState*)app;
  if (ctx_index < 0 || ctx_index >= MAX_SUPERVISORS) return -1;

  if (mutable_app) {
    if (!mutable_app->supervisor_camera_ready) {
      refresh_supervisor_camera_bindings(mutable_app);
    }
    return mutable_app->supervisor_to_camera[ctx_index];
  }

  return -1;
}

int app_get_inspection_display_contexts(const AppState* app,
                                        int start_index,
                                        int* out_ctx,
                                        int max_ctx,
                                        int* out_total)
{
  AppState* mutable_app = (AppState*)app;
  int sup_count = clamp_int(g_cfg.config.num_supervisors, 0, MAX_SUPERVISORS);
  int mapped[MAX_SUPERVISORS] = {0};
  int mapped_count = 0;
  int window = 0;
  int start = 0;
  int max_start = 0;

  if (out_total) *out_total = 0;
  if (!out_ctx || max_ctx <= 0) return 0;

  if (app) {
    if (mutable_app && !mutable_app->supervisor_camera_ready) {
      refresh_supervisor_camera_bindings(mutable_app);
    }
    for (int i = 0; mutable_app && i < mutable_app->supervisor_camera_count && mapped_count < MAX_SUPERVISORS; ++i) {
      mapped[mapped_count++] = mutable_app->supervisor_camera[i].supervisor_index;
    }
  }

  if (mapped_count == 0) {
    mapped_count = sup_count;
    for (int i = 0; i < mapped_count; ++i) mapped[i] = i;
  }

  if (out_total) *out_total = mapped_count;
  if (mapped_count <= 0) return 0;

  window = (mapped_count < max_ctx) ? mapped_count : max_ctx;
  max_start = mapped_count - window;
  start = clamp_int(start_index, 0, max_start);
  for (int i = 0; i < window; ++i) {
    out_ctx[i] = mapped[start + i];
  }
  return window;
}

enum { MAX_PAIR_TRACK_POSITIONS = 128 };

typedef struct PairCarrySlot {
  int active;
  int pair_index;
  int valid[MAX_PAIR_TRACK_POSITIONS + 1];
  int pass[MAX_PAIR_TRACK_POSITIONS + 1];
} PairCarrySlot;


typedef struct CamWorkCtx {
  AppState* app;
  CameraHandle* cam;
  int cam_index;
  LARGE_INTEGER freq;
  double acq_ms;
} CamWorkCtx;

static void camera_acquire_once(CamWorkCtx* ctx)
{
  if (!ctx) return;
  int i = ctx->cam_index;
  AppState* app = ctx->app;

  CameraImageRuntime* ci = &app->cam_image[i];
  Image8u* img = &ci->image;
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  if (!camera_acquire(ctx->cam, img, NULL)) {
    log_error(L"Camera acquire failed");
  }
  QueryPerformanceCounter(&t1);
  ctx->acq_ms = qpc_ms_since(t0, t1, ctx->freq);

  EnterCriticalSection(&app->status_lock);
  ci->last_acq_ms = ctx->acq_ms;
  camera_runtime_clear_frames(app, i);
  if (img->data) {
    if (ci->frame_count <= 0) {
      uint32_t frames = app->cam_cfgs[i].frames_per_image ? app->cam_cfgs[i].frames_per_image : 1;
      if (frames > MAX_FRAMES) frames = MAX_FRAMES;
      ci->frame_count = (int)frames;
    }
    if (ci->frame_count > 0) {
      uint32_t vis_idx = camera_runtime_get_visual_frame_index(app, ci);
      camera_runtime_set_frame_view(img, ci->frame_height, vis_idx, &app->render_frame_view[i]);
      camera_runtime_convert_to_bgra(&app->render_frame_view[i], &app->display_frame[i]);
    }
  } else {
    ci->frame_count = 0;
    ci->frame_height = 0;
    app->render_frame_view[i].data = NULL;
  }
  ci->last_frame_rate_fps = camera_compute_frame_rate_fps(ci->frame_count, ci->last_acq_ms, ci->last_rpm);
  LeaveCriticalSection(&app->status_lock);
}

static void camera_worker_task(void* task_ctx)
{
  CamWorkCtx* ctx = (CamWorkCtx*)task_ctx;
  camera_acquire_once(ctx);
}

typedef struct WorkerCycleState {
  int pending_result_valid;
  int pending_sup_pass[MAX_SUPERVISORS];
  int pending_sup_count;
  int cycle_sup_pass[MAX_SUPERVISORS];
  int cycle_sup_has_result[MAX_SUPERVISORS];
  int cycle_sup_position_1based[MAX_SUPERVISORS];
  int cycle_sup_count;
  int cycle_machine_position;
  ULONGLONG last_persist_ms;
  LARGE_INTEGER last_part;
  int pair_carry_initialized;
  int pair_carry_last_machine_position;
  PairCarrySlot pair_carry[MAX_SUPERVISORS];
} WorkerCycleState;

static int worker_batch_is_active(AppState* app)
{
  int batch_open = 0;
  int batch_suspended = 0;
  EnterCriticalSection(&app->status_lock);
  batch_open = app->batch.open;
  batch_suspended = app->batch.suspended;
  LeaveCriticalSection(&app->status_lock);
  return (batch_open && !batch_suspended) ? 1 : 0;
}

static void update_machine_position_from_plc(AppState* app, PlcHandle* plc)
{
  int pos = 0;
  int npos = g_cfg.config.machine_positions;
  if (npos < 1) npos = 36;
  if (!plc_get_position(plc, &pos)) return;
  if (pos < 1) pos = 1;
  if (pos > npos) pos = ((pos - 1) % npos) + 1;
  EnterCriticalSection(&app->status_lock);
  app->machine_position = pos;
  LeaveCriticalSection(&app->status_lock);
}

static InspectionExecMode worker_read_exec_mode(AppState* app)
{
  InspectionExecMode mode = INSPECTION_EXEC_NORMAL;
  EnterCriticalSection(&app->status_lock);
  mode = app->exec_mode;
  LeaveCriticalSection(&app->status_lock);
  return mode;
}

static int prepare_inspection_batch(AppState* app,
                                    int cam_count,
                                    LARGE_INTEGER freq,
                                    InspWorkBatch* insp_batch,
                                    int* out_insp_count)
{
  int sup_count = g_cfg.config.num_supervisors;
  sup_count = clamp_int(sup_count, 0, MAX_SUPERVISORS);
  if (out_insp_count) *out_insp_count = sup_count;

  EnterCriticalSection(&app->status_lock);
  for (int j = 0; j < sup_count; ++j) {
    supervisor_runtime_reset_cycle_state(&app->sup_rt[j]);
  }
  LeaveCriticalSection(&app->status_lock);

  ZeroMemory(insp_batch, sizeof(*insp_batch));
  int valid_insp = 0;
  if (!app->supervisor_camera_ready) {
    refresh_supervisor_camera_bindings(app);
  }
  for (int b = 0; b < app->supervisor_camera_count && valid_insp < MAX_SUPERVISORS; ++b) {
    int j = app->supervisor_camera[b].supervisor_index;
    int cam_idx = app->supervisor_camera[b].camera_index;
    if (j < 0 || j >= sup_count) continue;
    if (cam_idx < 0 || cam_idx >= cam_count) continue;
    insp_batch->ctx[valid_insp].app = app;
    insp_batch->ctx[valid_insp].ctx_index = j;
    insp_batch->ctx[valid_insp].cam_index = cam_idx;
    insp_batch->ctx[valid_insp].freq = freq;
    valid_insp++;
  }
  insp_batch->sup_count = valid_insp;
  insp_batch->next_index = 0;
  return valid_insp;
}

static void run_inspections(PTP_WORK insp_work, InspWorkBatch* insp_batch, int valid_insp)
{
  if (!insp_work || !insp_batch || valid_insp <= 0) return;
  for (int j = 0; j < valid_insp; ++j) SubmitThreadpoolWork(insp_work);
  WaitForThreadpoolWorkCallbacks(insp_work, FALSE);
}

static void apply_exec_mode_overrides(AppState* app,
                                      InspectionExecMode exec_mode,
                                      int* skip_batch_shift_update,
                                      int* force_reject_sample)
{
  if (!skip_batch_shift_update || !force_reject_sample) return;
  *skip_batch_shift_update = 0;
  *force_reject_sample = 0;

  if (exec_mode != INSPECTION_EXEC_CALIBRATION && exec_mode != INSPECTION_EXEC_VERIFICATION) return;

  int post_calibration_prompt = 0;
  EnterCriticalSection(&app->status_lock);
  switch (app->exec_mode) {
  case INSPECTION_EXEC_CALIBRATION:
    calibration_update_exec(app, skip_batch_shift_update, force_reject_sample, &post_calibration_prompt);
    break;
  case INSPECTION_EXEC_VERIFICATION:
    verification_runtime_update_exec(app, skip_batch_shift_update, force_reject_sample);
    break;
  default:
    break;
  }
  LeaveCriticalSection(&app->status_lock);

  if (post_calibration_prompt && app->hwnd) {
    PostMessageW(app->hwnd, APP_MSG_CALIBRATION_PROMPT, 0, 0);
  }
}

static int pair_track_positions(void)
{
  int npos = g_cfg.config.machine_positions;
  npos = clamp_int(npos, 1, MAX_PAIR_TRACK_POSITIONS);
  return npos;
}

static int normalize_position_1based(int pos_1based, int npos)
{
  if (npos < 1) return 1;
  if (pos_1based <= 0) return 1;
  while (pos_1based > npos) pos_1based -= npos;
  while (pos_1based < 1) pos_1based += npos;
  return pos_1based;
}

static int pair_track_machine_delta(int prev_pos_1based, int curr_pos_1based, int npos)
{
  int d = 0;
  if (npos < 1) return 0;
  if (prev_pos_1based <= 0 || curr_pos_1based <= 0) return 0;
  prev_pos_1based = normalize_position_1based(prev_pos_1based, npos);
  curr_pos_1based = normalize_position_1based(curr_pos_1based, npos);
  d = curr_pos_1based - prev_pos_1based;
  while (d < 0) d += npos;
  if (d >= npos) d %= npos;
  return d;
}

static void pair_track_rotate_slot(PairCarrySlot* slot, int delta, int npos)
{
  int tmp_valid[MAX_PAIR_TRACK_POSITIONS + 1] = {0};
  int tmp_pass[MAX_PAIR_TRACK_POSITIONS + 1] = {0};
  if (!slot || !slot->active) return;
  if (delta <= 0 || npos <= 1) return;
  for (int pos = 1; pos <= npos; ++pos) {
    int src = pos - delta;
    while (src < 1) src += npos;
    tmp_valid[pos] = slot->valid[src];
    tmp_pass[pos] = slot->pass[src];
  }
  for (int pos = 1; pos <= npos; ++pos) {
    slot->valid[pos] = tmp_valid[pos];
    slot->pass[pos] = tmp_pass[pos];
  }
}

static PairCarrySlot* pair_track_get_slot(WorkerCycleState* state, int pair_index)
{
  if (!state || pair_index < 0) return NULL;
  for (int i = 0; i < MAX_SUPERVISORS; ++i) {
    if (state->pair_carry[i].active && state->pair_carry[i].pair_index == pair_index) {
      return &state->pair_carry[i];
    }
  }
  for (int i = 0; i < MAX_SUPERVISORS; ++i) {
    if (!state->pair_carry[i].active) {
      state->pair_carry[i].active = 1;
      state->pair_carry[i].pair_index = pair_index;
      ZeroMemory(state->pair_carry[i].valid, sizeof(state->pair_carry[i].valid));
      ZeroMemory(state->pair_carry[i].pass, sizeof(state->pair_carry[i].pass));
      return &state->pair_carry[i];
    }
  }
  return NULL;
}

static void pair_track_rotate_for_cycle(WorkerCycleState* state)
{
  int npos = pair_track_positions();
  int curr = normalize_position_1based(state ? state->cycle_machine_position : 1, npos);
  if (!state) return;
  if (!state->pair_carry_initialized) {
    state->pair_carry_initialized = 1;
    state->pair_carry_last_machine_position = curr;
    return;
  }

  int delta = pair_track_machine_delta(state->pair_carry_last_machine_position, curr, npos);
  state->pair_carry_last_machine_position = curr;
  if (delta <= 0) return;

  for (int i = 0; i < MAX_SUPERVISORS; ++i) {
    pair_track_rotate_slot(&state->pair_carry[i], delta, npos);
  }
}

static int resolve_sort_position(int pos_1based, int fallback_rank)
{
  if (pos_1based > 0) return pos_1based;
  return 10000 + fallback_rank;
}

static void cache_cycle_results(AppState* app, int sup_count, int force_reject_sample, WorkerCycleState* state)
{
  if (!app || !state) return;

  int bounded_sup_count = clamp_int(sup_count, 0, MAX_SUPERVISORS);
  state->pending_sup_count = bounded_sup_count;
  state->cycle_sup_count = bounded_sup_count;

  EnterCriticalSection(&app->status_lock);
  state->cycle_machine_position = app->machine_position;
  for (int j = 0; j < state->pending_sup_count; ++j) {
    state->pending_sup_pass[j] = (app->sup_rt[j].has_result && app->sup_rt[j].pass) ? 1 : 0;
    state->cycle_sup_has_result[j] = app->sup_rt[j].has_result ? 1 : 0;
    state->cycle_sup_pass[j] = state->pending_sup_pass[j];
    state->cycle_sup_position_1based[j] = app->sup_rt[j].position_1based;
  }
  LeaveCriticalSection(&app->status_lock);

  if (force_reject_sample) {
    for (int j = 0; j < state->pending_sup_count; ++j) {
      state->pending_sup_pass[j] = 0;
      state->cycle_sup_pass[j] = 0;
    }
  }
  state->pending_result_valid = 1;
}

static void compute_cycle_counts(WorkerCycleState* state, uint64_t* pass_count, uint64_t* fail_count)
{
  int used[MAX_SUPERVISORS] = {0};
  int npos = pair_track_positions();
  if (!state || !pass_count || !fail_count) return;
  *pass_count = 0;
  *fail_count = 0;

  pair_track_rotate_for_cycle(state);

  for (int i = 0; i < state->cycle_sup_count; ++i) {
    int pair_index = g_cfg.config.supervisors[i].pair_index;
    int has = (!state->cycle_sup_has_result[i]) ? 0 : 1;
    int pass = (state->cycle_sup_pass[i]) ? 1 : 0;

    if (used[i]) continue;
    if (pair_index < 0) {
      used[i] = 1;
      if (!has) continue;
      if (pass) *pass_count += 1;
      else *fail_count += 1;
      continue;
    }

    int members[MAX_SUPERVISORS] = {0};
    int member_count = 0;
    for (int j = i; j < state->cycle_sup_count; ++j) {
      if (used[j]) continue;
      if (g_cfg.config.supervisors[j].pair_index == pair_index) {
        members[member_count++] = j;
      }
    }

    if (member_count < 2) {
      used[i] = 1;
      if (!has) continue;
      if (pass) *pass_count += 1;
      else *fail_count += 1;
      continue;
    }

    for (int m = 0; m < member_count; ++m) {
      used[members[m]] = 1;
    }

    // Execute pair chain in ascending position order (lowest position first).
    for (int a = 0; a < member_count; ++a) {
      for (int b = a + 1; b < member_count; ++b) {
        int ia = members[a];
        int ib = members[b];
        int pa = resolve_sort_position(state->cycle_sup_position_1based[ia], ia);
        int pb = resolve_sort_position(state->cycle_sup_position_1based[ib], ib);
        if (pb < pa) {
          int tmp = members[a];
          members[a] = members[b];
          members[b] = tmp;
        }
      }
    }

    PairCarrySlot* slot = pair_track_get_slot(state, pair_index);
    if (!slot) continue;

    for (int m = 0; m < member_count; ++m) {
      int idx = members[m];
      int pos = normalize_position_1based(state->cycle_sup_position_1based[idx], npos);
      int member_has = state->cycle_sup_has_result[idx] ? 1 : 0;
      int member_pass = state->cycle_sup_pass[idx] ? 1 : 0;
      int is_first = (m == 0);
      int is_last = (m == (member_count - 1));

      if (is_first) {
        if (member_has) {
          slot->valid[pos] = 1;
          slot->pass[pos] = member_pass;
        } else {
          slot->valid[pos] = 0;
        }
        continue;
      }

      if (!slot->valid[pos]) continue;
      if (!member_has) {
        // Sample reached this supervisor but no result is available: drop carried sample.
        slot->valid[pos] = 0;
        continue;
      }

      slot->pass[pos] = (slot->pass[pos] && member_pass) ? 1 : 0;
      if (is_last) {
        if (slot->pass[pos]) *pass_count += 1;
        else *fail_count += 1;
        slot->valid[pos] = 0;
      }
    }
  }
}

static void update_cycle_counters(AppState* app,
                                  const WorkerCycleState* state,
                                  int skip_batch_shift_update,
                                  uint64_t cycle_pass_count,
                                  uint64_t cycle_fail_count)
{
  EnterCriticalSection(&app->status_lock);
  app->total_cycles += 1;
  app->total_pass += cycle_pass_count;
  app->total_fail += cycle_fail_count;
  LeaveCriticalSection(&app->status_lock);

  if (!skip_batch_shift_update) {
    batch_on_cycle_result(app,
                          state->cycle_sup_pass,
                          state->cycle_sup_has_result,
                          state->cycle_sup_count,
                          cycle_pass_count,
                          cycle_fail_count);
    shift_on_cycle_result(app,
                          state->cycle_sup_pass,
                          state->cycle_sup_has_result,
                          state->cycle_sup_count,
                          cycle_pass_count,
                          cycle_fail_count);
    shift_report_on_cycle_result(app, state->cycle_sup_pass, state->cycle_sup_has_result, state->cycle_sup_count);
    batch_certificate_on_cycle_result(app);
  }
}

static void persist_cycle_state_if_due(AppState* app, WorkerCycleState* state, ULONGLONG persist_interval_ms)
{
  if (!app || !state) return;
  ULONGLONG now_ms = GetTickCount64();
  if (state->last_persist_ms != 0 && (now_ms - state->last_persist_ms) < persist_interval_ms) return;
  batch_save(app, BATCH_FILE_NAME);
  batch_certificate_save(app, BATCH_CERTIFICATE_FILE_NAME);
  batch_certificate_write(app, BATCH_CERTIFICATE_HISTORY_NAME);
  shift_save(app, SHIFT_FILE_NAME);
  shift_report_save(app, SHIFT_REPORT_FILE_NAME);
  state->last_persist_ms = now_ms;
}

static double update_cycle_timing(AppState* app, LARGE_INTEGER cycle_t0, LARGE_INTEGER cycle_t1, LARGE_INTEGER freq)
{
  double cyc_ms = qpc_ms_since(cycle_t0, cycle_t1, freq);
  EnterCriticalSection(&app->status_lock);
  app->last_cycle_elapsed_ms = cyc_ms;
  if (app->total_cycles > 0) {
    double n = (double)app->total_cycles;
    app->avg_cycle_elapsed_ms += (cyc_ms - app->avg_cycle_elapsed_ms) / n;
  } else {
    app->avg_cycle_elapsed_ms = cyc_ms;
  }
  LeaveCriticalSection(&app->status_lock);
  return cyc_ms;
}

static double avg_acq_ms_from_cam_ctx(int cam_count, const CamWorkCtx* cam_ctx)
{
  double sum = 0.0;
  int n = 0;
  if (!cam_ctx || cam_count <= 0) return 0.0;
  for (int i = 0; i < cam_count && i < MAX_CAMERAS; ++i) {
    sum += cam_ctx[i].acq_ms;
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

static void update_camera_rpm_from_plc(AppState* app, PlcHandle* plc)
{
  double rpm[MAX_CAMERAS] = {0};
  if (!app || !plc) return;
  int count = plc_read_camera_rpm(plc, rpm, app->camera_count);
  if (count < 0) count = 0;
  if (count > app->camera_count) count = app->camera_count;
  EnterCriticalSection(&app->status_lock);
  for (int i = 0; i < app->camera_count && i < MAX_CAMERAS; ++i) {
    app->cam_image[i].last_rpm = (i < count && rpm[i] > 0.0) ? rpm[i] : 0.0;
  }
  LeaveCriticalSection(&app->status_lock);
}

/*
 * Executes one full inspection worker cycle.
 *
 * Sequence:
 * 1) Refresh shift/shift-report current state and wait for the next part-in-place signal.
 * 2) Read PLC machine position + gauge data, and push previous cycle result back to PLC.
 * 3) Acquire camera images in parallel, then execute inspections for mapped supervisors.
 * 4) Apply execution-mode overrides (calibration/verification), compute cycle pass/fail totals,
 *    and update batch/shift/report counters.
 * 5) Persist periodic runtime state, update cycle timings, publish the double-buffered
 *    cycle snapshot, and trigger repaint.
 *
 * Concurrency:
 * - Shared mutable runtime fields are updated under app->status_lock.
 * - Snapshot publication happens after cycle state is updated so render/report readers see
 *   a coherent cycle view.
 *
 * Returns:
 * - 1 when the cycle completed (or no cycle was run because batch is inactive).
 * - 0 when stop/PLC/camera flow requests worker termination.
 */
static int run_worker_cycle(AppState* app,
                            PlcHandle* plc,
                            int cam_count,
                            CamWorkCtx* cam_ctx,
                            ThreadRuntimeWorker* cam_workers,
                            HANDLE* cam_done_events,
                            PTP_WORK insp_work,
                            InspWorkBatch* insp_batch,
                            LARGE_INTEGER freq,
                            WorkerCycleState* state,
                            ULONGLONG persist_interval_ms)
{
  LARGE_INTEGER cycle_t1 = {0};
  LARGE_INTEGER cycle_t0 = {0};

  // Step 1: Refresh shift state only while batch is open.
  int batch_open = 0;
  EnterCriticalSection(&app->status_lock);
  batch_open = app->batch.open;
  LeaveCriticalSection(&app->status_lock);
  if (batch_open) {
    int current_shift = shift_update_current(app);
    // Step 1b: Reuse the shift index computed above for shift-report state.
    shift_report_update_current(app, current_shift);
  }

  // Step 2: If batch is inactive, back off briefly and keep worker alive.
  if (!worker_batch_is_active(app)) {
    Sleep(50);
    return 1;
  }

  // Step 3: Wait for PLC part-in-place signal; stop cycle processing on shutdown/error.
  if (!plc_wait_part_in_place(plc, app->stop_event)) {
    return 0;
  }
  // Step 4: Mark cycle start timestamp.
  QueryPerformanceCounter(&cycle_t0);

  // Step 5: Import live PLC machine position and process data into runtime state.
  // Client performs one full PLC process-image read after part-in-place, then decoders consume cached bytes.
  plc_read_input_full(plc);
  update_machine_position_from_plc(app, plc);
  app_gauge_import_from_plc(app, plc);
  update_camera_rpm_from_plc(app, plc);

  // Step 6: Send previous cycle result to PLC (one-cycle delayed handshake), then clear PLC result latch.
  if (state->pending_result_valid) {
    plc_send_results(plc, state->pending_sup_pass, state->pending_sup_count);
  }
  plc_clear_result(plc);

  // Step 7: Compute part-to-part interval timing.
  LARGE_INTEGER now_part;
  QueryPerformanceCounter(&now_part);
  double part_ms = 0.0;
  if (state->last_part.QuadPart != 0) {
    part_ms = qpc_ms_since(state->last_part, now_part, freq);
  }
  state->last_part = now_part;

  // Step 8: Snapshot current execution mode for cycle-specific override logic.
  InspectionExecMode exec_mode = worker_read_exec_mode(app);

  // Step 9: Acquire all camera frames in parallel for this cycle.
  if (!thread_runtime_run_once(cam_count, cam_workers, cam_done_events, app->stop_event)) {
    return 0;
  }
  recording_runtime_enqueue_cycle(app);

  // Step 10: Publish the measured part interval to shared status.
  EnterCriticalSection(&app->status_lock);
  app->last_part_interval_ms = part_ms;
  LeaveCriticalSection(&app->status_lock);

  // Step 11: Build inspection batch for mapped supervisors and execute inspections.
  int sup_count = 0;
  int valid_insp = prepare_inspection_batch(app, cam_count, freq, insp_batch, &sup_count);
  run_inspections(insp_work, insp_batch, valid_insp);

  // Step 12: Apply calibration/verification behavior that can override normal cycle outcomes.
  int skip_batch_shift_update = 0;
  int force_reject_sample = 0;
  apply_exec_mode_overrides(app, exec_mode, &skip_batch_shift_update, &force_reject_sample);

  // Step 13: Cache supervisor pass/fail data for PLC feedback and counter updates.
  cache_cycle_results(app, sup_count, force_reject_sample, state);

  // Step 14: Aggregate cycle pass/fail totals and update production/batch/shift counters.
  uint64_t cycle_pass_count = 0;
  uint64_t cycle_fail_count = 0;
  compute_cycle_counts(state, &cycle_pass_count, &cycle_fail_count);
  update_cycle_counters(app, state, skip_batch_shift_update, cycle_pass_count, cycle_fail_count);

  // Step 15: Persist runtime state periodically (time-gated).
  persist_cycle_state_if_due(app, state, persist_interval_ms);

  // Step 16: Finalize cycle timing metrics.
  QueryPerformanceCounter(&cycle_t1);
  double cycle_ms = update_cycle_timing(app, cycle_t0, cycle_t1, freq);
  // Step 17: Publish coherent front-buffer snapshot for render/report consumers.
  {
    AppCycleSnapshot snapshot = {0};
    const double expected_avg_acq_ms = avg_acq_ms_from_cam_ctx(cam_count, cam_ctx);
    EnterCriticalSection(&app->status_lock);
    app_cycle_snapshot_fill_from_locked_state(app, &snapshot);
    LeaveCriticalSection(&app->status_lock);
    snapshot.last_part_interval_ms = part_ms;
    snapshot.last_cycle_elapsed_ms = cycle_ms;
    snapshot.avg_acq_ms = expected_avg_acq_ms;
    {
      if (abs_diff(snapshot.avg_acq_ms, expected_avg_acq_ms) > 1e-9) {
        log_errorf(L"Snapshot avg_acq_ms source mismatch in worker path: expected(cam_ctx)=%lf actual=%lf",
                   expected_avg_acq_ms,
                   snapshot.avg_acq_ms);
      }
    }
    app_cycle_snapshot_publish_prebuilt(app, &snapshot);
  }
  // Step 18: Request UI repaint and continue worker loop.
  InvalidateRect(app->hwnd, NULL, FALSE);
  return 1;
}


static DWORD WINAPI worker_thread_proc(LPVOID param)
{
  AppState* app = (AppState*)param;

  CameraHandle cams[MAX_CAMERAS] = {0};
  CamWorkCtx cam_ctx[MAX_CAMERAS] = {0};
  ThreadRuntimeWorker cam_workers[MAX_CAMERAS] = {0};
  HANDLE cam_threads[MAX_CAMERAS] = {0};
  HANDLE cam_done_events[MAX_CAMERAS] = {0};
  HANDLE cam_stop_event = NULL;
  int cam_count = app->camera_count;
  InspWorkBatch insp_batch = {0};
  PTP_WORK insp_work = NULL;
  PlcHandle plc = {0};
  WorkerCycleState cycle_state = {0};
  const ULONGLONG persist_interval_ms = 60000;
  LARGE_INTEGER freq;
  QueryPerformanceFrequency(&freq);

  PlcBackend plc_backend = (g_cfg.config.plc_backend == 1) ? PLC_BACKEND_HILSCHER : PLC_BACKEND_SIM;
  if (!plc_open(&plc, plc_backend, g_cfg.config.sim_cycle_ms)) {
    log_error(L"PLC open failed");
    return 1;
  }

  CameraBackend backend = (g_cfg.config.camera_backend == 1) ? CAMERA_BACKEND_SAPERA : CAMERA_BACKEND_SIM;
  for (int i = 0; i < cam_count; ++i) {
    if (!camera_open(&cams[i], &app->cam_cfgs[i], backend)) {
      log_error(L"Camera open failed");
      for (int j = 0; j < i; ++j) camera_close(&cams[j]);
      plc_close(&plc);
      return 1;
    }
  }

  for (int i = 0; i < cam_count; ++i) {
    cam_ctx[i].app = app;
    cam_ctx[i].cam = &cams[i];
    cam_ctx[i].cam_index = i;
    cam_ctx[i].freq = freq;
    cam_workers[i].task_ctx = &cam_ctx[i];
    cam_workers[i].task_fn = camera_worker_task;
  }

  if (!thread_runtime_start_workers(cam_workers, cam_count, cam_threads, cam_done_events, &cam_stop_event)) {
    for (int j = 0; j < cam_count; ++j) camera_close(&cams[j]);
    plc_close(&plc);
    return 1;
  }

  insp_work = CreateThreadpoolWork(inspect_work_cb, &insp_batch, &app->tp_env);
  if (!insp_work) {
    thread_runtime_stop_workers(cam_count, cam_workers, cam_threads, cam_stop_event);
    for (int j = 0; j < cam_count; ++j) camera_close(&cams[j]);
    plc_close(&plc);
    return 1;
  }

  for (;;) {
    if (WaitForSingleObject(app->stop_event, 0) == WAIT_OBJECT_0) {
      break;
    }

    if (!run_worker_cycle(app,
                          &plc,
                          cam_count,
                          cam_ctx,
                          cam_workers,
                          cam_done_events,
                          insp_work,
                          &insp_batch,
                          freq,
                          &cycle_state,
                          persist_interval_ms)) {
      break;
    }
  }

  thread_runtime_stop_workers(cam_count, cam_workers, cam_threads, cam_stop_event);
  if (insp_work) {
    WaitForThreadpoolWorkCallbacks(insp_work, TRUE);
    CloseThreadpoolWork(insp_work);
  }
  for (int i = 0; i < cam_count; ++i) {
    camera_close(&cams[i]);
  }
  plc_close(&plc);
  return 0;
}

int app_start(AppState* app)
{
  if (!app || app->running) {
    return 0;
  }

  init_camera_configs(app->cam_cfgs, &app->camera_count);
  refresh_supervisor_camera_bindings(app);
  for (int i = 0; i < app->camera_count; ++i) {
    if (!camera_runtime_allocate_buffers(app, &app->cam_cfgs[i], i)) {
      for (int j = 0; j <= i; ++j) {
        camera_runtime_release_buffers(app, j);
      }
      return 0;
    }
    app->cam_image[i].frame_count = 0;
    app->render_frame_view[i].data = NULL;
  }

  app->tp_pool = CreateThreadpool(NULL);
  if (!app->tp_pool) {
    for (int i = 0; i < app->camera_count; ++i) {
      camera_runtime_release_buffers(app, i);
    }
    return 0;
  }
  SetThreadpoolThreadMaximum(app->tp_pool, 4);
  SetThreadpoolThreadMinimum(app->tp_pool, 1);
  InitializeThreadpoolEnvironment(&app->tp_env);
  SetThreadpoolCallbackPool(&app->tp_env, app->tp_pool);

  app->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (!app->stop_event) {
    DestroyThreadpoolEnvironment(&app->tp_env);
    CloseThreadpool(app->tp_pool);
    app->tp_pool = NULL;
    for (int i = 0; i < app->camera_count; ++i) {
      camera_runtime_release_buffers(app, i);
    }
    return 0;
  }

  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    supervisor_runtime_assign_defaults(&app->sup_rt[c]);
  }
  if (!app_gauge_ensure_state(app)) {
    CloseHandle(app->stop_event);
    app->stop_event = NULL;
    DestroyThreadpoolEnvironment(&app->tp_env);
    CloseThreadpool(app->tp_pool);
    app->tp_pool = NULL;
    for (int i = 0; i < app->camera_count; ++i) {
      camera_runtime_release_buffers(app, i);
    }
    return 0;
  }
  app_gauge_assign_defaults(app);

  app->total_cycles = 0;
  app->total_pass = 0;
  app->total_fail = 0;
  app->last_cycle_elapsed_ms = 0.0;
  app->avg_cycle_elapsed_ms = 0.0;
  app->selected_supervisor_index = -1;
  app->exec_mode_supervisor_index = -1;
  app->exec_mode_cycles_left = 0;
  verification_runtime_reset(app, -1);
  app->calibration.supervisor_index = -1;
  app->calibration.raw_valid = 0;
  app->calibration.raw_px = 0.0;
  app->calibration.prompt_pending = 0;
  app->calibration.prompt_showing = 0;
  app->last_part_interval_ms = 0.0;
  app->machine_position = 0;
  recording_runtime_reset_state(app);
  for (int i = 0; i < MAX_CAMERAS; ++i) {
    app->cam_image[i].last_acq_ms = 0.0;
    app->cam_image[i].last_frame_rate_fps = 0.0;
    app->cam_image[i].last_rpm = 0.0;
  }
  app_cycle_snapshot_init(app);
  app_cycle_snapshot_publish(app);

  app->worker_thread = CreateThread(NULL, 0, worker_thread_proc, app, 0, NULL);
  if (!app->worker_thread) {
    CloseHandle(app->stop_event);
    app->stop_event = NULL;
    DestroyThreadpoolEnvironment(&app->tp_env);
    CloseThreadpool(app->tp_pool);
    app->tp_pool = NULL;
    for (int i = 0; i < app->camera_count; ++i) {
      camera_runtime_release_buffers(app, i);
    }
    return 0;
  }

  app->running = 1;
  return 1;
}

void app_stop(AppState* app)
{
  if (!app) return;

  if (!app->running) return;

  if (app->stop_event) {
    SetEvent(app->stop_event);
  }

  if (app->worker_thread) {
    WaitForSingleObject(app->worker_thread, INFINITE);
    CloseHandle(app->worker_thread);
    app->worker_thread = NULL;
  }

  recording_runtime_set_enabled(app, 0);

  if (app->stop_event) {
    CloseHandle(app->stop_event);
    app->stop_event = NULL;
  }

  if (app->tp_pool) {
    DestroyThreadpoolEnvironment(&app->tp_env);
    CloseThreadpool(app->tp_pool);
    app->tp_pool = NULL;
  }

  for (int i = 0; i < app->camera_count; ++i) {
    camera_runtime_release_buffers(app, i);
  }
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    supervisor_runtime_free_edge_scratch(&app->sup_rt[c]);
  }
  app_gauge_release_state(app);

  app->running = 0;
  app_cycle_snapshot_publish(app);
}

void app_clear_images(AppState* app)
{
  for (int i = 0; i < MAX_CAMERAS; ++i) {
    camera_runtime_release_buffers(app, i);
  }
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    supervisor_runtime_free_edge_scratch(&app->sup_rt[c]);
  }
  app_gauge_release_state(app);
  app_cycle_snapshot_publish(app);
}

int app_run_single_cycle(AppState* app)
{
  if (!app || app->running) return 0;
  if (app->work_mode != APP_MODE_EDIT) return 0;

  init_camera_configs(app->cam_cfgs, &app->camera_count);
  refresh_supervisor_camera_bindings(app);
  for (int i = 0; i < app->camera_count; ++i) {
    if (!app->cam_image[i].image.data || !app->display_frame[i].data) {
      if (!camera_runtime_allocate_buffers(app, &app->cam_cfgs[i], i)) {
        return 0;
      }
      app->cam_image[i].frame_count = 0;
    }
  }

  CameraHandle cams[MAX_CAMERAS] = {0};
  CameraBackend backend = (g_cfg.config.camera_backend == 1) ? CAMERA_BACKEND_SAPERA : CAMERA_BACKEND_SIM;
  for (int i = 0; i < app->camera_count; ++i) {
    if (!camera_open(&cams[i], &app->cam_cfgs[i], backend)) {
      for (int j = 0; j < i; ++j) camera_close(&cams[j]);
      return 0;
    }
  }

  LARGE_INTEGER freq;
  QueryPerformanceFrequency(&freq);

  // Acquire one image for each camera (single cycle snapshot).
  for (int i = 0; i < app->camera_count; ++i) {
    CameraImageRuntime* ci = &app->cam_image[i];
    Image8u* img = &ci->image;
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    if (!camera_acquire(&cams[i], img, NULL)) {
      log_error(L"Camera acquire failed (single cycle)");
    }
    QueryPerformanceCounter(&t1);

    EnterCriticalSection(&app->status_lock);
    ci->last_acq_ms = qpc_ms_since(t0, t1, freq);
    camera_runtime_clear_frames(app, i);
    if (img->data) {
      if (ci->frame_count <= 0) {
        uint32_t frames = app->cam_cfgs[i].frames_per_image ? app->cam_cfgs[i].frames_per_image : 1;
        if (frames > MAX_FRAMES) frames = MAX_FRAMES;
        ci->frame_count = (int)frames;
      }
      if (ci->frame_count > 0) {
        uint32_t vis_idx = camera_runtime_get_visual_frame_index(app, ci);
        camera_runtime_set_frame_view(img, ci->frame_height, vis_idx, &app->render_frame_view[i]);
        camera_runtime_convert_to_bgra(&app->render_frame_view[i], &app->display_frame[i]);
      }
    }
    ci->last_frame_rate_fps = camera_compute_frame_rate_fps(ci->frame_count, ci->last_acq_ms, ci->last_rpm);
    LeaveCriticalSection(&app->status_lock);
  }

  // Run inspections once only for the displayed edit supervisor.
  int sup_count = g_cfg.config.num_supervisors;
  sup_count = clamp_int(sup_count, 0, MAX_SUPERVISORS);
  int edit_ctx = app->edit_supervisor_index;
  if (edit_ctx < 0) edit_ctx = 0;
  if (edit_ctx >= sup_count) edit_ctx = sup_count - 1;
  if (edit_ctx >= 0) {
    int cam_idx_chk = app_resolve_supervisor_camera_index(app, edit_ctx);
    if (cam_idx_chk < 0 || cam_idx_chk >= app->camera_count) {
      edit_ctx = -1;
    }
  }
  EnterCriticalSection(&app->status_lock);
  for (int j = 0; j < sup_count; ++j) {
    supervisor_runtime_reset_cycle_state(&app->sup_rt[j]);
  }
  LeaveCriticalSection(&app->status_lock);

  if (edit_ctx >= 0) {
    InspWorkBatch insp_batch = {0};
    int cam_idx = app_resolve_supervisor_camera_index(app, edit_ctx);
    insp_batch.ctx[0].app = app;
    insp_batch.ctx[0].ctx_index = edit_ctx;
    insp_batch.ctx[0].cam_index = cam_idx;
    insp_batch.ctx[0].freq = freq;
    insp_batch.sup_count = 1;
    insp_batch.next_index = 0;
    inspect_work_cb(NULL, &insp_batch, NULL);
  }

  for (int i = 0; i < app->camera_count; ++i) {
    camera_close(&cams[i]);
  }

  InvalidateRect(app->hwnd, NULL, FALSE);
  app_cycle_snapshot_publish(app);
  return 1;
}

void app_set_exec_mode(AppState* app, InspectionExecMode mode)
{
  int sup_count = g_cfg.config.num_supervisors;
  int sel = 0;
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  sel = app->selected_supervisor_index;
  sup_count = clamp_int(sup_count, 1, MAX_SUPERVISORS);
  if (sel >= sup_count) sel = -1;
  app->selected_supervisor_index = sel;
  if ((mode == INSPECTION_EXEC_CALIBRATION || mode == INSPECTION_EXEC_VERIFICATION) && sel < 0) {
    LeaveCriticalSection(&app->status_lock);
    return;
  }
  app->exec_mode = mode;
  app->exec_mode_supervisor_index = (mode == INSPECTION_EXEC_NORMAL) ? -1 : sel;
  if (mode == INSPECTION_EXEC_CALIBRATION) app->exec_mode_cycles_left = 8;
  else if (mode == INSPECTION_EXEC_VERIFICATION) app->exec_mode_cycles_left = 8;
  else app->exec_mode_cycles_left = 0;
  if (mode == INSPECTION_EXEC_CALIBRATION) {
    app->calibration.supervisor_index = sel;
    app->calibration.raw_valid = 0;
    app->calibration.raw_px = 0.0;
    app->calibration.prompt_pending = 0;
    app->calibration.prompt_showing = 0;
  }
  if (mode == INSPECTION_EXEC_VERIFICATION) {
    verification_runtime_reset(app, sel);
    app->calibration.prompt_pending = 0;
    app->calibration.prompt_showing = 0;
  } else if (mode == INSPECTION_EXEC_NORMAL) {
    verification_runtime_reset_cycle(app);
    app->calibration.raw_valid = 0;
    app->calibration.prompt_pending = 0;
  }
  LeaveCriticalSection(&app->status_lock);
  app_cycle_snapshot_publish(app);
}





