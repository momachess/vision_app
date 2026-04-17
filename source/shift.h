#pragma once

typedef struct ShiftRuntimeState {
  int current;
  int anchor_ymd;
  int current_shift_changed;
  int suspended;
  uint64_t cycles;
  uint64_t pass;
  uint64_t fail;
} ShiftRuntimeState;

typedef struct AppState AppState;

void shift_reset(ShiftRuntimeState* shift);
int shift_load(AppState* app, const wchar_t* path);
int shift_save(AppState* app, const wchar_t* path);
void shift_resume(AppState* app);
void shift_suspend(AppState* app);
int shift_update_current(AppState* app);
void shift_on_cycle_result(AppState* app,
                           const int* ctx_pass,
                           const int* ctx_has_result,
                           int ctx_count,
                           uint64_t grouped_pass_count,
                           uint64_t grouped_fail_count);
void shift_on_batch_close(AppState* app);
