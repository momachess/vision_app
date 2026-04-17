#pragma once
#include "config_runtime.h"

typedef enum PlcBackend {
  PLC_BACKEND_SIM = 0,
  PLC_BACKEND_HILSCHER = 1
} PlcBackend;

typedef struct PlcGaugeSample {
  int valid;
  double lsl;
  double usl;
  int value_count;
  double value_by_supervisor[MAX_SUPERVISORS];
} PlcGaugeSample;

typedef struct PlcApi {
  int (*open)(struct PlcHandle* plc, int sim_cycle_ms);
  int (*wait_part_in_place)(struct PlcHandle* plc, HANDLE stop_event);
  int (*get_position)(struct PlcHandle* plc, int* out_position_1based);
  int (*read_input_full)(struct PlcHandle* plc);
  int (*read_gauges)(struct PlcHandle* plc, PlcGaugeSample* out_samples, int max_samples);
  int (*read_camera_rpm)(struct PlcHandle* plc, double* out_rpm, int max_cameras);
  void (*clear_result)(struct PlcHandle* plc);
  void (*send_results)(struct PlcHandle* plc, const int* ctx_pass, int ctx_count);
  void (*close)(struct PlcHandle* plc);
} PlcApi;

typedef struct PlcHandle {
  int backend;
  const PlcApi* api;
  void* impl;
  int current_position_1based;
  int position_sync_seen;
} PlcHandle;

int plc_open(PlcHandle* plc, PlcBackend backend, int sim_cycle_ms);
int plc_wait_part_in_place(PlcHandle* plc, HANDLE stop_event);
int plc_get_position(PlcHandle* plc, int* out_position_1based);
int plc_read_input_full(PlcHandle* plc);
int plc_read_gauges(PlcHandle* plc, PlcGaugeSample* out_samples, int max_samples);
int plc_read_camera_rpm(PlcHandle* plc, double* out_rpm, int max_cameras);
void plc_clear_result(PlcHandle* plc);
void plc_send_results(PlcHandle* plc, const int* ctx_pass, int ctx_count);
void plc_close(PlcHandle* plc);
void plc_position_reset(PlcHandle* plc);
void plc_position_update_on_part_in_place_edge(PlcHandle* plc, int pos1_at_supervisor1);

const PlcApi* plc_sim_api(void);
const PlcApi* plc_hilscher_api(void);

