#include "supervisor_runtime.h"
#include "app.h"
#include "common.h"

void supervisor_runtime_free_edge_scratch(SupervisorRuntimeState* sup)
{
  if (!sup) return;
  if (sup->edge_scratch) {
    free(sup->edge_scratch);
    sup->edge_scratch = NULL;
  }
  sup->edge_scratch_cap = 0;
}

void supervisor_runtime_assign_defaults(SupervisorRuntimeState* sup)
{
  if (!sup) return;
  sup->has_result = 0;
  sup->pass = 0;
  sup->position_1based = 0;
  sup->ref.valid = 0;
  sup->ref.x = 0.0;
  sup->ref.y = 0.0;
  sup->ref.lr_roi_valid = 0;
  sup->ref.lr_roi.x = 0;
  sup->ref.lr_roi.y = 0;
  sup->ref.lr_roi.w = 0;
  sup->ref.lr_roi.h = 0;
  sup->ref.bottom_roi_valid = 0;
  sup->ref.bottom_roi.x = 0;
  sup->ref.bottom_roi.y = 0;
  sup->ref.bottom_roi.w = 0;
  sup->ref.bottom_roi.h = 0;
  sup->inspect_ms = 0.0;
  for (int m = 0; m < MAX_MEASUREMENTS; ++m) {
    _snwprintf_s(sup->meas[m].algo_id,
                 sizeof(sup->meas[m].algo_id) / sizeof(sup->meas[m].algo_id[0]),
                 _TRUNCATE, L"mean_distance");
    sup->meas[m].result.pass = MEAS_RESULT_FAIL;
    sup->meas[m].result.output = 0.0;
    sup->meas[m].roi.has = 0;
    sup->meas[m].roi.value.x = 0;
    sup->meas[m].roi.value.y = 0;
    sup->meas[m].roi.value.w = 0;
    sup->meas[m].roi.value.h = 0;
    sup->meas[m].roi_first.has = 0;
    sup->meas[m].roi_first.value.x = 0;
    sup->meas[m].roi_first.value.y = 0;
    sup->meas[m].roi_first.value.w = 0;
    sup->meas[m].roi_first.value.h = 0;
    sup->meas[m].roi_last.has = 0;
    sup->meas[m].roi_last.value.x = 0;
    sup->meas[m].roi_last.value.y = 0;
    sup->meas[m].roi_last.value.w = 0;
    sup->meas[m].roi_last.value.h = 0;
    sup->meas[m].edge_left.has = 0;
    sup->meas[m].edge_left.value = 0.0;
    sup->meas[m].edge_right.has = 0;
    sup->meas[m].edge_right.value = 0.0;
    sup->meas[m].hist_head = 0;
    sup->meas[m].hist_count = 0;
    sup->meas[m].frame_count = 0;
    for (int h = 0; h < MAX_HIST_COUNT; ++h) {
      sup->meas[m].hist[h] = 0.0;
      sup->meas[m].hist_pos[h] = 0;
    }
    for (int f = 0; f < MAX_FRAMES; ++f) {
      for (int vi = 0; vi < MAX_MEASUREMENT_VALUES_PER_FRAME; ++vi) {
        sup->meas[m].result.values[f][vi].has = 0;
        sup->meas[m].result.values[f][vi].value = 0.0;
        sup->meas[m].result.values[f][vi].pass = MEAS_RESULT_FAIL;
      }
    }
  }
}

void supervisor_runtime_reset_cycle_state(SupervisorRuntimeState* sup)
{
  if (!sup) return;
  sup->has_result = 0;
  sup->position_1based = 0;
}

