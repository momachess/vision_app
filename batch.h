#pragma once
#include "config_runtime.h"

typedef struct BatchRuntimeState {
  int open;
  int suspended;
  uint64_t cycles;
  uint64_t pass;
  uint64_t fail;
  uint64_t ctx_pass[MAX_SUPERVISORS];
  uint64_t ctx_fail[MAX_SUPERVISORS];
  wchar_t code[64];
} BatchRuntimeState;

typedef struct AppState AppState;

void batch_open(AppState* app);
void batch_resume(AppState* app);
void batch_suspend(AppState* app);
void batch_close(AppState* app);
void batch_on_cycle_result(AppState* app,
                           const int* ctx_pass,
                           const int* ctx_has_result,
                           int ctx_count,
                           uint64_t grouped_pass_count,
                           uint64_t grouped_fail_count);
int batch_load(AppState* app, const wchar_t* path);
int batch_save(AppState* app, const wchar_t* path);
