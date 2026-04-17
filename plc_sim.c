#include "plc.h"
#include "config.h"
#include "common.h"

typedef struct PlcSim {
  HANDLE part_event;
  HANDLE thread;
  HANDLE stop_event;
  int cycle_ms;
  volatile LONG sim_position_1based;
  volatile LONG pos1_at_sup1;
} PlcSim;

static DWORD WINAPI plc_sim_thread(LPVOID param)
{
  PlcSim* sim = (PlcSim*)param;
  if (!sim) return 0;

  for (;;) {
    DWORD w = WaitForSingleObject(sim->stop_event, (DWORD)sim->cycle_ms);
    if (w == WAIT_OBJECT_0) break;   // requested stop
    if (w == WAIT_TIMEOUT) {
      {
        int npos = g_cfg.config.machine_positions;
        LONG cur = InterlockedCompareExchange(&sim->sim_position_1based, 0, 0);
        if (npos < 1) npos = 36;
        if (cur < 1 || cur > npos) cur = 0;
        cur += 1;
        if (cur > npos) cur = 1;
        InterlockedExchange(&sim->sim_position_1based, cur);
        InterlockedExchange(&sim->pos1_at_sup1, (cur == 1) ? 1 : 0);
      }
      SetEvent(sim->part_event);      // trigger part-in-place
      continue;
    }
    break;                            // wait error
  }
  return 0;
}

static int plc_open_impl(PlcHandle* plc, int sim_cycle_ms)
{
  if (!plc) return 0;
  PlcSim* sim = (PlcSim*)calloc(1, sizeof(PlcSim));
  if (!sim) return 0;

  sim->cycle_ms = (sim_cycle_ms > 0) ? sim_cycle_ms : 750;
  sim->part_event = CreateEventW(NULL, FALSE, FALSE, NULL);  // auto-reset
  sim->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);   // manual-reset
  if (!sim->part_event || !sim->stop_event) {
    log_error(L"PLC sim event creation failed");
    if (sim->part_event) CloseHandle(sim->part_event);
    if (sim->stop_event) CloseHandle(sim->stop_event);
    free(sim);
    return 0;
  }

  sim->thread = CreateThread(NULL, 0, plc_sim_thread, sim, 0, NULL);
  if (!sim->thread) {
    CloseHandle(sim->part_event);
    CloseHandle(sim->stop_event);
    free(sim);
    return 0;
  }

  plc->impl = sim;
  sim->sim_position_1based = 0;
  sim->pos1_at_sup1 = 0;
  plc_position_reset(plc);
  return 1;
}

static int plc_wait_part_in_place_impl(PlcHandle* plc, HANDLE stop_event)
{
  PlcSim* sim = (PlcSim*)plc->impl;
  if (!sim) return 0;
  HANDLE handles[2] = { stop_event, sim->part_event };
  DWORD wait = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
  if (wait == WAIT_OBJECT_0) return 0;      // application stop
  if (wait == WAIT_OBJECT_0 + 1) {          // part-in-place event
    int pos1 = (InterlockedCompareExchange(&sim->pos1_at_sup1, 0, 0) != 0) ? 1 : 0;
    plc_position_update_on_part_in_place_edge(plc, pos1);
    return 1;
  }
  return 0;
}

static void plc_clear_result_impl(PlcHandle* plc)
{
  (void)plc;
}

static int plc_get_position_impl(PlcHandle* plc, int* out_position_1based)
{
  if (!plc || !out_position_1based) return 0;
  *out_position_1based = plc->current_position_1based;
  return (*out_position_1based > 0) ? 1 : 0;
}

static int plc_read_input_full_impl(PlcHandle* plc)
{
  PlcSim* sim = plc ? (PlcSim*)plc->impl : NULL;
  if (!sim) return 0;
  return 1; // simulator has no separate process-image transfer step
}

static int plc_read_gauges_impl(PlcHandle* plc, PlcGaugeSample* out_samples, int max_samples)
{
  PlcSim* sim = plc ? (PlcSim*)plc->impl : NULL;
  if (!sim || !out_samples || max_samples <= 0) return 0;
  int count = max_samples;
  if (count > MAX_GAUGES) count = MAX_GAUGES;
  LONG pos = (LONG)(plc ? plc->current_position_1based : 0);
  int pos_term = (pos > 0) ? (int)pos : 0;
  for (int i = 0; i < count; ++i) {
    int center = 1000 + (i * 100) + pos_term; // hundredths of mm
    out_samples[i].valid = 1;
    out_samples[i].lsl = (double)(center - 50);
    out_samples[i].usl = (double)(center + 50);
    out_samples[i].value_count = MAX_SUPERVISORS;
    for (int s = 0; s < MAX_SUPERVISORS; ++s) {
      out_samples[i].value_by_supervisor[s] = (double)(center + (s * 2));
    }
  }
  return count;
}

static int plc_read_camera_rpm_impl(PlcHandle* plc, double* out_rpm, int max_cameras)
{
  PlcSim* sim = plc ? (PlcSim*)plc->impl : NULL;
  if (!sim || !out_rpm || max_cameras <= 0) return 0;
  int count = max_cameras;
  if (count > MAX_CAMERAS) count = MAX_CAMERAS;
  LONG pos = (LONG)(plc ? plc->current_position_1based : 0);
  double pos_term = (pos > 0) ? (double)(pos % 10) : 0.0;
  for (int i = 0; i < count; ++i) {
    out_rpm[i] = 48.0 + (double)(i * 6) + pos_term * 0.25;
  }
  return count;
}

static void plc_send_results_impl(PlcHandle* plc, const int* ctx_pass, int ctx_count)
{
  (void)plc;
  wchar_t buf[256];
  int overall_pass = 1;
  if (ctx_count > MAX_SUPERVISORS) ctx_count = MAX_SUPERVISORS;
  for (int i = 0; i < ctx_count; ++i) {
    if (!ctx_pass || !ctx_pass[i]) {
      overall_pass = 0;
      break;
    }
  }
  _snwprintf_s(buf, sizeof(buf) / sizeof(wchar_t), _TRUNCATE, L"PLC: overall=%s ctx_count=%d",
               overall_pass ? L"ACCEPT" : L"REJECT", ctx_count);
  log_info(buf);
}

static void plc_close_impl(PlcHandle* plc)
{
  if (!plc || !plc->impl) return;
  PlcSim* sim = (PlcSim*)plc->impl;
  SetEvent(sim->stop_event);
  WaitForSingleObject(sim->thread, INFINITE);
  CloseHandle(sim->thread);
  CloseHandle(sim->part_event);
  CloseHandle(sim->stop_event);
  free(sim);
  plc->impl = NULL;
}

const PlcApi* plc_sim_api(void)
{
  static const PlcApi api = {
    plc_open_impl,
    plc_wait_part_in_place_impl,
    plc_get_position_impl,
    plc_read_input_full_impl,
    plc_read_gauges_impl,
    plc_read_camera_rpm_impl,
    plc_clear_result_impl,
    plc_send_results_impl,
    plc_close_impl
  };
  return &api;
}
