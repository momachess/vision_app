#pragma once
#include "config_runtime.h"

typedef struct BatchCertificateMeasurementRecord {
  wchar_t name[MAX_MEAS_ID];
  uint64_t samples;
  uint64_t pass;
  uint64_t fail;
  double sum;
  double min;
  double max;
} BatchCertificateMeasurementRecord;

typedef struct BatchCertificateRuntimeState {
  int suspended;
  wchar_t batch_code[64];
  wchar_t recipe_code[64];
  wchar_t open_date[32];
  BatchCertificateMeasurementRecord meas[MAX_MEASUREMENTS];
} BatchCertificateRuntimeState;

typedef struct AppState AppState;

void batch_certificate_reset(BatchCertificateRuntimeState* cert);
void batch_certificate_open(AppState* app, const wchar_t* batch_code, const wchar_t* recipe_name);
void batch_certificate_resume(AppState* app);
void batch_certificate_suspend(AppState* app);
void batch_certificate_close(AppState* app, const wchar_t* report_path);
void batch_certificate_write(AppState* app, const wchar_t* report_path);
int batch_certificate_load(AppState* app, const wchar_t* path);
int batch_certificate_save(AppState* app, const wchar_t* path);
void batch_certificate_on_cycle_result(AppState* app);
