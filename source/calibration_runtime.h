#pragma once

typedef struct AppState AppState;

void calibration_update_exec(AppState* app, int* skip_batch_shift_update, int* force_reject_sample, int* post_calibration_prompt);

