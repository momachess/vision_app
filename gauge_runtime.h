#pragma once

#include "config_runtime.h"

#ifndef MAX_HIST_COUNT
#define MAX_HIST_COUNT 64
#endif

typedef enum GaugeQualityClass {
  GAUGE_QUALITY_UNKNOWN = 0,
  GAUGE_QUALITY_LOW = 1,
  GAUGE_QUALITY_IN_RANGE = 2,
  GAUGE_QUALITY_HIGH = 3
} GaugeQualityClass;

typedef struct GaugeRuntimeState {
  int enabled;
  int has_lsl_usl;
  double lsl;
  double usl;
  int has_value[MAX_SUPERVISORS];
  double value[MAX_SUPERVISORS];
  int quality_class[MAX_SUPERVISORS]; // GaugeQualityClass
  double hist[MAX_SUPERVISORS][MAX_HIST_COUNT];
  int hist_pos[MAX_SUPERVISORS][MAX_HIST_COUNT];
  int hist_head[MAX_SUPERVISORS];
  int hist_count[MAX_SUPERVISORS];
} GaugeRuntimeState;

typedef struct AppState AppState;
typedef struct PlcHandle PlcHandle;

void gauge_runtime_assign_defaults(AppState* app);
void gauge_runtime_import_from_plc(AppState* app, PlcHandle* plc);
