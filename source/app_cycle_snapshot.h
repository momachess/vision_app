#pragma once

#include "common.h"
#include "config_runtime.h"
#include "gauge_runtime.h"
#include "supervisor_runtime.h"

typedef struct AppState AppState;

typedef struct AppCycleSupervisorSnapshot {
  int position_1based;
  int has_result;
  int pass;
  int ref_valid;
  double ref_x;
  double ref_y;
  int ref_lr_roi_valid;
  RectU32 ref_lr_roi;
  int ref_bottom_roi_valid;
  RectU32 ref_bottom_roi;
  double inspect_ms;
  MeasurementRuntimeState meas[MAX_MEASUREMENTS];
} AppCycleSupervisorSnapshot;

typedef struct AppCycleSnapshot {
  uint64_t total_cycles;
  uint64_t total_pass;
  uint64_t total_fail;
  uint64_t batch_cycles;
  uint64_t batch_pass;
  uint64_t batch_fail;
  uint64_t batch_ctx_pass[MAX_SUPERVISORS];
  uint64_t batch_ctx_fail[MAX_SUPERVISORS];
  uint64_t shift_cycles;
  uint64_t shift_pass;
  uint64_t shift_fail;
  uint64_t shift_ctx_cycles[MAX_SUPERVISORS];
  uint64_t shift_ctx_pass[MAX_SUPERVISORS];
  uint64_t shift_ctx_fail[MAX_SUPERVISORS];
  double last_part_interval_ms;
  double last_cycle_elapsed_ms;
  double avg_cycle_elapsed_ms;
  double avg_acq_ms;
  double avg_acq_fps;
  double avg_cam_rpm;
  double avg_insp_ms;
  double cam_acq_fps[MAX_CAMERAS];
  double cam_rpm[MAX_CAMERAS];
  int machine_position;
  int exec_mode;
  int exec_mode_cycles_left;
  int exec_mode_supervisor_index;
  int verification_collect_highlight;
  int batch_open;
  int batch_suspended;
  int shift_current;
  int shift_suspended;
  AppCycleSupervisorSnapshot supervisors[MAX_SUPERVISORS];
  wchar_t batch_code[64];
  wchar_t recipe_code[64];
  GaugeRuntimeState gauges[MAX_GAUGES];
} AppCycleSnapshot;

void app_cycle_snapshot_init(AppState* app);
void app_cycle_snapshot_fill_from_locked_state(const AppState* app, AppCycleSnapshot* snapshot);
void app_cycle_snapshot_publish_prebuilt(AppState* app, const AppCycleSnapshot* snapshot);
void app_cycle_snapshot_publish(AppState* app);
/*
 * Returns a pointer to the current front snapshot buffer.
 * Contract: the pointer remains valid only until up to two subsequent
 * snapshot publish swaps; callers must not retain it across future publishes.
 */
const AppCycleSnapshot* app_cycle_snapshot_get(const AppState* app);
