#include "gauge_runtime.h"
#include "app.h"
#include "app_gauge.h"
#include "plc.h"
#include "common.h"

void gauge_runtime_assign_defaults(AppState* app)
{
  GaugeRuntimeState* gauges = app_gauge_runtime_states(app);
  if (!app || !gauges) return;
  for (int i = 0; i < MAX_GAUGES; ++i) {
    gauges[i].enabled = (i < g_cfg.recipe.num_gauges && g_cfg.recipe.gauges[i].enabled) ? 1 : 0;
    gauges[i].has_lsl_usl = 0;
    gauges[i].lsl = 0.0;
    gauges[i].usl = 0.0;
    for (int s = 0; s < MAX_SUPERVISORS; ++s) {
      gauges[i].has_value[s] = 0;
      gauges[i].value[s] = 0.0;
      gauges[i].quality_class[s] = GAUGE_QUALITY_UNKNOWN;
      gauges[i].hist_head[s] = 0;
      gauges[i].hist_count[s] = 0;
      for (int h = 0; h < MAX_HIST_COUNT; ++h) {
        gauges[i].hist[s][h] = 0.0;
        gauges[i].hist_pos[s][h] = 0;
      }
    }
  }
}

static int classify_gauge_value(double value_mm, double lsl_mm, double usl_mm)
{
  if (usl_mm < lsl_mm) return GAUGE_QUALITY_UNKNOWN;
  if (value_mm < lsl_mm) return GAUGE_QUALITY_LOW;
  if (value_mm > usl_mm) return GAUGE_QUALITY_HIGH;
  return GAUGE_QUALITY_IN_RANGE;
}

static int gauge_position_for_supervisor(const AppState* app, int supervisor_index)
{
  int npos = (g_cfg.config.machine_positions > 0) ? g_cfg.config.machine_positions : 36;
  int pos = 0;
  if (!app || supervisor_index < 0 || supervisor_index >= MAX_SUPERVISORS) return 1;
  pos = app->sup_rt[supervisor_index].position_1based;
  if (pos <= 0) {
    pos = resolve_position_1based_from_base_and_offset(app->machine_position,
                                                       g_cfg.config.supervisors[supervisor_index].position_offset,
                                                       g_cfg.config.machine_positions);
  }
  return clamp_int(pos, 1, npos);
}

void gauge_runtime_import_from_plc(AppState* app, PlcHandle* plc)
{
  const double centi_mm_to_mm = 0.01;
  int sup_count = clamp_int(g_cfg.config.num_supervisors, 0, MAX_SUPERVISORS);
  PlcGaugeSample samples[MAX_GAUGES] = {0};
  GaugeRuntimeState* gauges = app_gauge_runtime_states(app);
  if (!app || !gauges || !plc) return;
  int count = plc_read_gauges(plc, samples, MAX_GAUGES);
  EnterCriticalSection(&app->status_lock);
  for (int i = 0; i < MAX_GAUGES; ++i) {
    int enabled = (i < g_cfg.recipe.num_gauges && g_cfg.recipe.gauges[i].enabled) ? 1 : 0;
    gauges[i].enabled = enabled;
    gauges[i].has_lsl_usl = 0;
    gauges[i].lsl = 0.0;
    gauges[i].usl = 0.0;
    for (int s = 0; s < MAX_SUPERVISORS; ++s) {
      gauges[i].has_value[s] = 0;
      gauges[i].value[s] = 0.0;
      gauges[i].quality_class[s] = GAUGE_QUALITY_UNKNOWN;
    }
    if (enabled && i < count && samples[i].valid) {
      gauges[i].has_lsl_usl = 1;
      gauges[i].lsl = samples[i].lsl * centi_mm_to_mm;
      gauges[i].usl = samples[i].usl * centi_mm_to_mm;
      for (int s = 0; s < sup_count && s < samples[i].value_count; ++s) {
        int sup_gauge_enabled = (g_cfg.config.supervisors[s].gauge_import_enabled != 0) ? 1 : 0;
        if (!sup_gauge_enabled) continue;
        gauges[i].has_value[s] = 1;
        gauges[i].value[s] = samples[i].value_by_supervisor[s] * centi_mm_to_mm;
        gauges[i].quality_class[s] = classify_gauge_value(gauges[i].value[s],
                                                          gauges[i].lsl,
                                                          gauges[i].usl);
        {
          int head = gauges[i].hist_head[s];
          int count_hist = gauges[i].hist_count[s];
          int pos = gauge_position_for_supervisor(app, s);
          gauges[i].hist[s][head] = gauges[i].value[s];
          gauges[i].hist_pos[s][head] = pos;
          head = (head + 1) % MAX_HIST_COUNT;
          if (count_hist < MAX_HIST_COUNT) count_hist++;
          gauges[i].hist_head[s] = head;
          gauges[i].hist_count[s] = count_hist;
        }
      }
    }
  }
  LeaveCriticalSection(&app->status_lock);
}
