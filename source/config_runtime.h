#pragma once
#include "common.h"

#define MAX_CAMERAS 9
#define MAX_FRAMES 32
#define MAX_INSPECTIONS 16
#define MAX_SUPERVISORS 9
#define MAX_MEASUREMENTS 40
#define MAX_GAUGES 16
#define MAX_SHIFTS 3
#define MAX_MEAS_ID 32

typedef enum RefType {
  REF_NONE = 0,
  REF_VIAL = 1
} RefType;

typedef struct CameraParams {
  wchar_t serial[64];
  uint32_t width;
  uint32_t height;
  uint32_t frames_per_image;
} CameraParams;

typedef struct ConfigFileMeta {
  wchar_t name[64];
  wchar_t version[32];
} ConfigFileMeta;

typedef struct ShiftParams {
  int enabled;
  int start_hour; // 0-23
  int start_min;  // 0-59
} ShiftParams;

typedef struct SupervisorParams {
  wchar_t name[64];
  wchar_t camera_serial[64]; // camera identity for this context
  int pair_index; // supervisors with the same non-negative index are treated as paired
  int gauge_import_enabled; // 1=import gauge values for this supervisor, 0=ignore
  int position_offset; // offset (in machine positions) from context1 position
  RectU32 margin;
  double scale_factor;
} SupervisorParams;

typedef struct ConfigInfo {
  ConfigFileMeta info;
  int sim_cycle_ms;
  wchar_t sim_image_folder[260];

  int machine_positions; // carousel/starwheel positions
  int camera_backend; // 0 = sim, 1 = sapera
  int plc_backend;    // 0 = sim, 1 = hilscher
  ShiftParams shifts[MAX_SHIFTS];
  int num_cameras;
  CameraParams cameras[MAX_CAMERAS];
  int num_supervisors;
  SupervisorParams supervisors[MAX_SUPERVISORS];
} ConfigInfo;

typedef struct AppConfig AppConfig;

void config_set_defaults(AppConfig* cfg);
int config_load(const wchar_t* path, AppConfig* cfg);
int config_save(const wchar_t* path, const AppConfig* cfg);
int config_save_supervisor_scale_factors(const wchar_t* path, const AppConfig* cfg);
int config_supervisor_pair_member_count(const ConfigInfo* cfg, int supervisor_index);
int config_supervisor_is_paired(const ConfigInfo* cfg, int supervisor_index);


