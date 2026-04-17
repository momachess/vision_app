#pragma once

#include "config_runtime.h"

#define MAX_SUPERVISOR_TYPES 16
#define MAX_SUPERVISOR_TYPE_MEASUREMENTS MAX_MEASUREMENTS
#define MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS 8

typedef struct SupervisorTypeMeasurementResultRef {
  // Measurement that produces the upstream AlgoResult.
  wchar_t source_measurement_unique_id[64];
  // AlgoResult identifier consumed by the target measurement.
  wchar_t result_id[MAX_MEASUREMENTS];
} SupervisorTypeMeasurementResultRef;

typedef struct SupervisorTypeMeasurementResultRefs {
  int count;
  SupervisorTypeMeasurementResultRef items[MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS];
} SupervisorTypeMeasurementResultRefs;

typedef struct SupervisorTypeMeasurementConfig {
  wchar_t measurement_unique_id[64];
  wchar_t algo_id[32];
  SupervisorTypeMeasurementResultRefs used_results;
} SupervisorTypeMeasurementConfig;

typedef struct SupervisorTypeItem {
  wchar_t unique_id[64];
  wchar_t name[64];
  int num_measurements;
  SupervisorTypeMeasurementConfig measurements[MAX_SUPERVISOR_TYPE_MEASUREMENTS];
} SupervisorTypeItem;

typedef struct SupervisorTypeList {
  int count;
  SupervisorTypeItem items[MAX_SUPERVISOR_TYPES];
} SupervisorTypeList;

extern const SupervisorTypeList g_supervisor_types;

const SupervisorTypeItem* supervisor_type_find_by_unique_id(const wchar_t* unique_id);
const SupervisorTypeItem* supervisor_type_find_by_measurement_unique_ids(
  const wchar_t measurement_unique_ids[][64], int measurement_count);
int supervisor_type_init_measurements_for_item(SupervisorTypeItem* item);
void supervisor_type_init_measurements_for_list(SupervisorTypeList* list);
const wchar_t* supervisor_type_algo_for_measurement(
  const SupervisorTypeItem* supervisor_type, const wchar_t* measurement_unique_id);
void supervisor_type_init_measurement_algo_ids(
  const SupervisorTypeItem* supervisor_type,
  const wchar_t measurement_unique_ids[][64],
  int measurement_count,
  wchar_t out_algo_ids[][32],
  const wchar_t* fallback_algo_id);
void supervisor_type_init_measurement_result_refs(
  const SupervisorTypeItem* supervisor_type,
  const wchar_t measurement_unique_ids[][64],
  int measurement_count,
  SupervisorTypeMeasurementResultRefs* out_result_refs);
