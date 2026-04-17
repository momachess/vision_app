#pragma once
#include "config_runtime.h"
#include "standard_measurements.h"
#include "algos.h"
#include "supervisor_types.h"

typedef struct MeasurementParams {
  wchar_t algo_id[32];
  RectI32 roi;
  double min;
  double max;
} MeasurementParams;

typedef struct MeasurementDef {
  // stable identifier from StandardMeasurementItem.unique_id
  wchar_t unique_id[64];
  // display label shown in UI/reporting
  wchar_t name[MAX_MEAS_ID];
  MeasurementLimitMode limit_mode;
  MeasurementParams p;
  AlgoFn algo_fn;
  SupervisorTypeMeasurementResultRefs used_results;
} MeasurementDef;

typedef struct RecipeFileMeta {
  wchar_t name[64];
  wchar_t version[32];
  wchar_t supervisor_type_unique_id[64];
} RecipeFileMeta;

typedef struct SupervisorMeasurementDef {
  int idx; // index into measurement defs
  int status; // 1=active, 0=inactive
  int rejection; // 1=active, 0=inactive
  // unique identifier from StandardMeasurementItem.unique_id
  wchar_t unique_id[64];
} SupervisorMeasurementDef;

typedef struct SupervisorDef {
  int ref_enabled;
  RefType ref_type;
  uint32_t ref_row_offset;
  int num_meas;
  SupervisorMeasurementDef meas[MAX_MEASUREMENTS];
} SupervisorDef;

typedef struct GaugeDef {
  int enabled;
  wchar_t name[64];
} GaugeDef;

typedef struct RecipeInfo {
  RecipeFileMeta info;
  uint32_t threshold_intensity;
  int num_measurements;
  MeasurementDef meas[MAX_MEASUREMENTS];
  SupervisorDef supervisors[MAX_SUPERVISORS];
  int num_gauges;
  GaugeDef gauges[MAX_GAUGES];
} RecipeInfo;

void recipe_set_defaults(AppConfig* cfg);
int recipe_load(const wchar_t* path, AppConfig* cfg);
void recipe_init_measurement_result_refs_for_session_recipe(AppConfig* cfg);
int recipe_write_new(const wchar_t* path,
                     const wchar_t* recipe_name,
                     const wchar_t* supervisor_type_unique_id,
                     const AppConfig* cfg);



