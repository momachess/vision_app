#pragma once
#include "config_runtime.h"

typedef struct ShiftSimpleReportState {
  int current;
  int suspended;
  uint64_t ctx_cycles[MAX_SUPERVISORS];
  uint64_t ctx_pass[MAX_SUPERVISORS];
  uint64_t ctx_fail[MAX_SUPERVISORS];
} ShiftSimpleReportState;

void shift_report_reset(ShiftSimpleReportState* rep);
void shift_report_on_cycle(ShiftSimpleReportState* rep, const int* ctx_pass, const int* ctx_has_result, int ctx_count);
int shift_report_parse_key_value(ShiftSimpleReportState* rep, const wchar_t* key, const wchar_t* val);
void shift_report_write_yaml(FILE* f, const ShiftSimpleReportState* rep);
void shift_report_write_csv_header(FILE* f);
void shift_report_write_csv_row(FILE* f, const ShiftSimpleReportState* rep);

typedef struct AppState AppState;
int shift_report_load(AppState* app, const wchar_t* path);
int shift_report_save(AppState* app, const wchar_t* path);
void shift_report_resume(AppState* app);
void shift_report_suspend(AppState* app);
void shift_report_update_current(AppState* app, int shift_current);
void shift_report_on_cycle_result(AppState* app, const int* ctx_pass, const int* ctx_has_result, int ctx_count);
void shift_report_on_batch_close(AppState* app);
