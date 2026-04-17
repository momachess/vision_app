#pragma once

#include "gauge_runtime.h"

typedef struct AppState AppState;
typedef struct PlcHandle PlcHandle;

typedef struct AppGaugeState {
  GaugeRuntimeState gauges[MAX_GAUGES];
} AppGaugeState;

int app_gauge_ensure_state(AppState* app);
void app_gauge_release_state(AppState* app);
void app_gauge_assign_defaults(AppState* app);
void app_gauge_import_from_plc(AppState* app, PlcHandle* plc);

GaugeRuntimeState* app_gauge_runtime_states(AppState* app);
const GaugeRuntimeState* app_gauge_runtime_states_const(const AppState* app);
