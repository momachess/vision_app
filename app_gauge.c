#include "app_gauge.h"

#include <stdlib.h>

#include "app.h"

int app_gauge_ensure_state(AppState* app)
{
  if (!app) return 0;
  if (app->gauge_state) return 1;
  app->gauge_state = (AppGaugeState*)calloc(1, sizeof(AppGaugeState));
  return app->gauge_state ? 1 : 0;
}

void app_gauge_release_state(AppState* app)
{
  if (!app || !app->gauge_state) return;
  free(app->gauge_state);
  app->gauge_state = NULL;
}

void app_gauge_assign_defaults(AppState* app)
{
  if (!app_gauge_ensure_state(app)) return;
  gauge_runtime_assign_defaults(app);
}

void app_gauge_import_from_plc(AppState* app, PlcHandle* plc)
{
  if (!app || !plc) return;
  if (!app_gauge_ensure_state(app)) return;
  gauge_runtime_import_from_plc(app, plc);
}

GaugeRuntimeState* app_gauge_runtime_states(AppState* app)
{
  if (!app || !app->gauge_state) return NULL;
  return app->gauge_state->gauges;
}

const GaugeRuntimeState* app_gauge_runtime_states_const(const AppState* app)
{
  if (!app || !app->gauge_state) return NULL;
  return app->gauge_state->gauges;
}
