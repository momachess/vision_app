#include "plc.h"
#include "common.h"
#include "config.h"

void plc_position_reset(PlcHandle* plc)
{
  if (!plc) return;
  plc->current_position_1based = 0;
  plc->position_sync_seen = 0;
}

void plc_position_update_on_part_in_place_edge(PlcHandle* plc, int pos1_at_supervisor1)
{
  int npos = 0;
  int next = 0;
  if (!plc) return;

  npos = g_cfg.config.machine_positions;
  if (npos < 1) npos = 36;

  if (pos1_at_supervisor1) {
    plc->current_position_1based = 1;
    plc->position_sync_seen = 1;
    return;
  }

  if (!plc->position_sync_seen || plc->current_position_1based <= 0) return;
  next = plc->current_position_1based + 1;
  if (next > npos) next = 1;
  plc->current_position_1based = next;
}

int plc_open(PlcHandle* plc, PlcBackend backend, int sim_cycle_ms)
{
  if (!plc) return 0;
  plc->backend = backend;
  plc->api = NULL;
  plc->impl = NULL;
  plc_position_reset(plc);

  const PlcApi* api = (backend == PLC_BACKEND_HILSCHER) ? plc_hilscher_api() : plc_sim_api();
  if (backend == PLC_BACKEND_HILSCHER) {
    if (api && api->open && api->open(plc, sim_cycle_ms)) {
      plc->api = api;
      return 1;
    }
    log_error(L"Hilscher PLC open failed; falling back to simulator");
    plc->backend = PLC_BACKEND_SIM;
  }

  api = plc_sim_api();
  if (!api || !api->open || !api->open(plc, sim_cycle_ms)) {
    return 0;
  }
  plc->api = api;
  plc->backend = PLC_BACKEND_SIM;
  return 1;
}

int plc_wait_part_in_place(PlcHandle* plc, HANDLE stop_event)
{
  if (!plc || !plc->api || !plc->api->wait_part_in_place) return 0;
  return plc->api->wait_part_in_place(plc, stop_event);
}

int plc_get_position(PlcHandle* plc, int* out_position_1based)
{
  if (!out_position_1based) return 0;
  if (!plc) return 0;
  *out_position_1based = plc->current_position_1based;
  return (*out_position_1based > 0) ? 1 : 0;
}

int plc_read_input_full(PlcHandle* plc)
{
  if (!plc || !plc->api || !plc->api->read_input_full) return 0;
  return plc->api->read_input_full(plc);
}

int plc_read_gauges(PlcHandle* plc, PlcGaugeSample* out_samples, int max_samples)
{
  if (!out_samples || max_samples <= 0) return 0;
  if (!plc || !plc->api || !plc->api->read_gauges) return 0;
  return plc->api->read_gauges(plc, out_samples, max_samples);
}

int plc_read_camera_rpm(PlcHandle* plc, double* out_rpm, int max_cameras)
{
  if (!out_rpm || max_cameras <= 0) return 0;
  if (!plc || !plc->api || !plc->api->read_camera_rpm) return 0;
  return plc->api->read_camera_rpm(plc, out_rpm, max_cameras);
}

void plc_clear_result(PlcHandle* plc)
{
  if (!plc || !plc->api || !plc->api->clear_result) return;
  plc->api->clear_result(plc);
}

void plc_send_results(PlcHandle* plc, const int* ctx_pass, int ctx_count)
{
  if (!plc || !plc->api || !plc->api->send_results) return;
  plc->api->send_results(plc, ctx_pass, ctx_count);
}

void plc_close(PlcHandle* plc)
{
  if (!plc) return;
  if (plc->api && plc->api->close) plc->api->close(plc);
  plc->api = NULL;
  plc->impl = NULL;
  plc_position_reset(plc);
}
