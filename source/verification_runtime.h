#pragma once

#include "supervisor_runtime.h"

typedef struct VerificationRuntimeState {
  int collect_done;
  int popup_visible;
  int popup_supervisor_index;
  int popup_meas_count;
  int popup_pass;
  int collect_highlight_cycles_left;
  MeasurementRuntimeState popup_meas[MAX_MEASUREMENTS];
} VerificationRuntimeState;

typedef struct AppState AppState;

void verification_runtime_reset(AppState* app, int popup_supervisor_index);
void verification_runtime_reset_cycle(AppState* app);
void verification_runtime_update_exec(AppState* app, int* skip_batch_shift_update, int* force_reject_sample);
