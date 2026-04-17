#pragma once

#include "config_runtime.h"

typedef enum MeasurementLimitMode {
  LIMIT_MODE_BOTH = 0,
  LIMIT_MODE_ONLY_MIN = 1,
  LIMIT_MODE_ONLY_MAX = 2
} MeasurementLimitMode;

typedef struct StandardMeasurementItem {
  wchar_t unique_id[64];
  wchar_t name[MAX_MEAS_ID];
  MeasurementLimitMode limit_mode;
} StandardMeasurementItem;

typedef struct StandardMeasurementList {
  int count;
  StandardMeasurementItem items[MAX_MEASUREMENTS];
} StandardMeasurementList;

extern const StandardMeasurementList g_standard_measurements;
