#pragma once

#include "config_runtime.h"

#ifndef MAX_HIST_COUNT
#define MAX_HIST_COUNT 64
#endif

typedef enum MeasurementResultClass {
  MEAS_RESULT_PASS = 0,
  MEAS_RESULT_LOW = 1,
  MEAS_RESULT_HIGH = 2,
  MEAS_RESULT_FAIL = 3
} MeasurementResultClass;

enum { MAX_MEASUREMENT_VALUES_PER_FRAME = 2 };

typedef struct MeasurementValueSample {
  double value;
  int has;
  MeasurementResultClass pass;
} MeasurementValueSample;

typedef struct MeasurementResult {
  MeasurementValueSample values[MAX_FRAMES][MAX_MEASUREMENT_VALUES_PER_FRAME];
  MeasurementResultClass pass;
  double output;
} MeasurementResult;

typedef struct MeasurementRuntimeState {
  wchar_t algo_id[32];
  MeasurementResult result;
  RoiSample roi;
  RoiSample roi_first;
  RoiSample roi_last;
  ScalarSample edge_left;
  ScalarSample edge_right;
  int frame_count;
  double hist[MAX_HIST_COUNT];
  int hist_pos[MAX_HIST_COUNT];
  int hist_head;
  int hist_count;
} MeasurementRuntimeState;

typedef struct SupervisorReferenceState {
  int valid;
  double x;
  double y;
  int lr_roi_valid;
  RectU32 lr_roi;
  int bottom_roi_valid;
  RectU32 bottom_roi;
} SupervisorReferenceState;

typedef struct SupervisorRuntimeState {
  int has_result;
  int pass;
  int position_1based;
  double* edge_scratch;
  uint32_t edge_scratch_cap;
  SupervisorReferenceState ref;
  double inspect_ms;
  MeasurementRuntimeState meas[MAX_MEASUREMENTS];
} SupervisorRuntimeState;

typedef struct AppState AppState;

static inline int resolve_position_1based_from_base_and_offset(int base_pos_1based,
                                                                int position_offset,
                                                                int machine_positions)
{
  int npos = (machine_positions > 0) ? machine_positions : 36;
  int pos = (base_pos_1based < 1) ? 1 : base_pos_1based;
  pos += position_offset;
  while (pos < 1) pos += npos;
  while (pos > npos) pos -= npos;
  return pos;
}

void supervisor_runtime_free_edge_scratch(SupervisorRuntimeState* sup);
void supervisor_runtime_assign_defaults(SupervisorRuntimeState* sup);
void supervisor_runtime_reset_cycle_state(SupervisorRuntimeState* sup);
