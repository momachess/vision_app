#include "supervisor_types.h"

#include <wchar.h>

static int supervisor_type_effective_measurement_count(const SupervisorTypeItem* supervisor_type)
{
  if (!supervisor_type) return 0;

  int count = supervisor_type->num_measurements;
  if (count > 0 && count <= MAX_SUPERVISOR_TYPE_MEASUREMENTS) return count;

  count = 0;
  for (int i = 0; i < MAX_SUPERVISOR_TYPE_MEASUREMENTS; ++i) {
    if (supervisor_type->measurements[i].measurement_unique_id[0] == L'\0') break;
    count++;
  }
  return count;
}

const SupervisorTypeList g_supervisor_types = {
  2,
  {
    {
      L"vial_injection",
      L"Vial Injection",
      20,
      {
        { L"body_diameter", L"mean_distance" },
        { L"rim_diameter", L"max_distance" },
        { L"neck_diameter", L"min_distance" },
        { L"rim_height_partial", L"mean_distance" },
        { L"rim_height_total", L"mean_distance" },
        { L"neck_height", L"mean_distance" },
        { L"shoulder_angle", L"shoulder_angle",
          { 4,
            {
              { L"body_diameter", L"edge_left" },
              { L"neck_diameter", L"edge_left" },
              { L"neck_diameter", L"edge_right" },
              { L"body_diameter", L"edge_right" }
            }
          }
        },
        { L"rim_oscillation", L"mean_distance" },
        { L"rim_angle_below", L"mean_distance" },
        { L"rim_ovalization", L"mean_distance" },
        { L"top_flatness", L"mean_distance" },
        { L"shoulder_diameter", L"mean_distance" },
        { L"shoulder_swelling", L"mean_distance" },
        { L"shoulder_radius", L"mean_distance" },
        { L"rim_angle_above", L"mean_distance" },
        { L"rim_diameter_top", L"mean_distance" },
        { L"shoulder_height", L"mean_distance" },
        { L"shoulder_uneven", L"mean_distance" },
        { L"neck_diameter_min", L"min_distance" },
        { L"neck_diameter_delta", L"mean_distance" },
      }
    },
    {
      L"vial_thread",
      L"Vial Thread",
      21,
      {
        { L"body_diameter", L"mean_distance" },
        { L"neck_diameter", L"min_distance" },
        { L"neck_height", L"mean_distance" },
        { L"neck_height_on_thread_crest", L"mean_distance" },
        { L"shoulder_angle", L"shoulder_angle",
          { 4,
            {
              { L"body_diameter", L"edge_left" },
              { L"neck_diameter", L"edge_left" },
              { L"neck_diameter", L"edge_right" },
              { L"body_diameter", L"edge_right" }
            }
          }
        },
        { L"thread_oscillation", L"mean_distance" },
        { L"thread_diameter_crest", L"mean_distance" },
        { L"thread_diameter_root", L"mean_distance" },
        { L"thread_pitch", L"mean_distance" },
        { L"top_flatness", L"mean_distance" },
        { L"thread_lip_height", L"mean_distance" },
        { L"shoulder_height_intersection", L"mean_distance" },
        { L"thread_ovalization", L"mean_distance" },
        { L"shoulder_diameter", L"mean_distance" },
        { L"shoulder_swelling", L"mean_distance" },
        { L"shoulder_height", L"mean_distance" },
        { L"shoulder_radius", L"mean_distance" },
        { L"neck_oscillation", L"mean_distance" },
        { L"chuck_oscillation", L"mean_distance" },
        { L"thread_continuous", L"mean_distance" },
        { L"neck_diameter_min", L"min_distance" }
      }
    },
  }
};

static void supervisor_type_reset_measurements(SupervisorTypeItem* item)
{
  if (!item) return;
  item->num_measurements = 0;
  for (int i = 0; i < MAX_SUPERVISOR_TYPE_MEASUREMENTS; ++i) {
    item->measurements[i].measurement_unique_id[0] = L'\0';
    item->measurements[i].algo_id[0] = L'\0';
    item->measurements[i].used_results.count = 0;
    for (int r = 0; r < MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS; ++r) {
      item->measurements[i].used_results.items[r].source_measurement_unique_id[0] = L'\0';
      item->measurements[i].used_results.items[r].result_id[0] = L'\0';
    }
  }
}

static int supervisor_type_add_measurement(SupervisorTypeItem* item,
                                           const wchar_t* measurement_unique_id,
                                           const wchar_t* algo_id)
{
  if (!item || !measurement_unique_id || measurement_unique_id[0] == L'\0' || !algo_id || algo_id[0] == L'\0') {
    return -1;
  }
  if (item->num_measurements < 0 || item->num_measurements >= MAX_SUPERVISOR_TYPE_MEASUREMENTS) return -1;
  int idx = item->num_measurements++;
  _snwprintf_s(item->measurements[idx].measurement_unique_id,
               sizeof(item->measurements[idx].measurement_unique_id) / sizeof(item->measurements[idx].measurement_unique_id[0]),
               _TRUNCATE, L"%s", measurement_unique_id);
  _snwprintf_s(item->measurements[idx].algo_id,
               sizeof(item->measurements[idx].algo_id) / sizeof(item->measurements[idx].algo_id[0]),
               _TRUNCATE, L"%s", algo_id);
  return idx;
}

static int supervisor_type_add_used_result_ref(SupervisorTypeItem* item,
                                               int measurement_idx,
                                               const wchar_t* source_measurement_unique_id,
                                               const wchar_t* result_id)
{
  if (!item || measurement_idx < 0 || measurement_idx >= MAX_SUPERVISOR_TYPE_MEASUREMENTS) return 0;
  if (!source_measurement_unique_id || source_measurement_unique_id[0] == L'\0') return 0;
  if (!result_id || result_id[0] == L'\0') return 0;

  SupervisorTypeMeasurementResultRefs* refs = &item->measurements[measurement_idx].used_results;
  if (refs->count < 0) refs->count = 0;
  if (refs->count >= MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS) return 0;

  int ref_idx = refs->count++;
  _snwprintf_s(refs->items[ref_idx].source_measurement_unique_id,
               sizeof(refs->items[ref_idx].source_measurement_unique_id)
                 / sizeof(refs->items[ref_idx].source_measurement_unique_id[0]),
               _TRUNCATE, L"%s", source_measurement_unique_id);
  _snwprintf_s(refs->items[ref_idx].result_id,
               sizeof(refs->items[ref_idx].result_id)
                 / sizeof(refs->items[ref_idx].result_id[0]),
               _TRUNCATE, L"%s", result_id);
  return 1;
}

static int supervisor_type_init_vial_injection_measurements(SupervisorTypeItem* item)
{
  int idx = -1;
  if (!item) return 0;
  supervisor_type_reset_measurements(item);
  idx = supervisor_type_add_measurement(item, L"body_diameter", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_diameter", L"max_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_diameter", L"min_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_height_partial", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_height_total", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_height", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_angle", L"shoulder_angle"); if (idx < 0) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"body_diameter", L"edge_left")) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"neck_diameter", L"edge_left")) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"neck_diameter", L"edge_right")) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"body_diameter", L"edge_right")) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_oscillation", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_angle_below", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_ovalization", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"top_flatness", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_diameter", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_swelling", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_radius", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_angle_above", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"rim_diameter_top", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_height", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_uneven", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_diameter_min", L"min_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_diameter_delta", L"mean_distance"); if (idx < 0) return 0;
  return 1;
}

static int supervisor_type_init_vial_thread_measurements(SupervisorTypeItem* item)
{
  int idx = -1;
  if (!item) return 0;
  supervisor_type_reset_measurements(item);
  idx = supervisor_type_add_measurement(item, L"body_diameter", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_diameter", L"min_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_height", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_height_on_thread_crest", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_angle", L"shoulder_angle"); if (idx < 0) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"body_diameter", L"edge_left")) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"neck_diameter", L"edge_left")) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"neck_diameter", L"edge_right")) return 0;
  if (!supervisor_type_add_used_result_ref(item, idx, L"body_diameter", L"edge_right")) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_oscillation", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_diameter_crest", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_diameter_root", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_pitch", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"top_flatness", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_lip_height", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_height_intersection", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_ovalization", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_diameter", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_swelling", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_height", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"shoulder_radius", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_oscillation", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"chuck_oscillation", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"thread_continuous", L"mean_distance"); if (idx < 0) return 0;
  idx = supervisor_type_add_measurement(item, L"neck_diameter_min", L"min_distance"); if (idx < 0) return 0;
  return 1;
}

int supervisor_type_init_measurements_for_item(SupervisorTypeItem* item)
{
  if (!item || item->unique_id[0] == L'\0') return 0;

  if (_wcsicmp(item->unique_id, L"vial_injection") == 0) {
    if (item->name[0] == L'\0') {
      _snwprintf_s(item->name, sizeof(item->name) / sizeof(item->name[0]), _TRUNCATE, L"%s", L"Vial Injection");
    }
    return supervisor_type_init_vial_injection_measurements(item);
  }
  if (_wcsicmp(item->unique_id, L"vial_thread") == 0) {
    if (item->name[0] == L'\0') {
      _snwprintf_s(item->name, sizeof(item->name) / sizeof(item->name[0]), _TRUNCATE, L"%s", L"Vial Thread");
    }
    return supervisor_type_init_vial_thread_measurements(item);
  }

  supervisor_type_reset_measurements(item);
  return 0;
}

void supervisor_type_init_measurements_for_list(SupervisorTypeList* list)
{
  if (!list) return;
  int count = list->count;
  if (count < 0) count = 0;
  if (count > MAX_SUPERVISOR_TYPES) count = MAX_SUPERVISOR_TYPES;
  for (int i = 0; i < count; ++i) {
    (void)supervisor_type_init_measurements_for_item(&list->items[i]);
  }
}

static const SupervisorTypeMeasurementConfig* supervisor_type_find_measurement_config(
  const SupervisorTypeItem* supervisor_type, const wchar_t* measurement_unique_id)
{
  if (!supervisor_type || !measurement_unique_id || measurement_unique_id[0] == L'\0') return NULL;
  int measurement_count = supervisor_type_effective_measurement_count(supervisor_type);
  for (int i = 0; i < measurement_count; ++i) {
    if (_wcsicmp(supervisor_type->measurements[i].measurement_unique_id, measurement_unique_id) == 0) {
      return &supervisor_type->measurements[i];
    }
  }
  return NULL;
}

const SupervisorTypeItem* supervisor_type_find_by_unique_id(const wchar_t* unique_id)
{
  if (!unique_id || unique_id[0] == L'\0') return NULL;
  int count = g_supervisor_types.count;
  if (count < 0) count = 0;
  if (count > MAX_SUPERVISOR_TYPES) count = MAX_SUPERVISOR_TYPES;
  for (int i = 0; i < count; ++i) {
    if (_wcsicmp(g_supervisor_types.items[i].unique_id, unique_id) == 0) {
      return &g_supervisor_types.items[i];
    }
  }
  return NULL;
}

const SupervisorTypeItem* supervisor_type_find_by_measurement_unique_ids(
  const wchar_t measurement_unique_ids[][64], int measurement_count)
{
  if (!measurement_unique_ids || measurement_count <= 0) return NULL;
  int type_count = g_supervisor_types.count;
  if (type_count < 0) type_count = 0;
  if (type_count > MAX_SUPERVISOR_TYPES) type_count = MAX_SUPERVISOR_TYPES;
  for (int t = 0; t < type_count; ++t) {
    const SupervisorTypeItem* st = &g_supervisor_types.items[t];
    int st_measurement_count = supervisor_type_effective_measurement_count(st);
    if (st_measurement_count != measurement_count) continue;
    int match = 1;
    for (int i = 0; i < st_measurement_count && match; ++i) {
      const wchar_t* expected = st->measurements[i].measurement_unique_id;
      int found = 0;
      if (!expected || expected[0] == L'\0') {
        match = 0;
        break;
      }
      for (int m = 0; m < measurement_count; ++m) {
        const wchar_t* actual = measurement_unique_ids[m];
        if (actual && actual[0] != L'\0' && _wcsicmp(expected, actual) == 0) {
          found = 1;
          break;
        }
      }
      if (!found) match = 0;
    }
    if (match) return st;
  }
  return NULL;
}

const wchar_t* supervisor_type_algo_for_measurement(
  const SupervisorTypeItem* supervisor_type, const wchar_t* measurement_unique_id)
{
  const SupervisorTypeMeasurementConfig* cfg =
    supervisor_type_find_measurement_config(supervisor_type, measurement_unique_id);
  if (!cfg) return NULL;
  return cfg->algo_id;
}

void supervisor_type_init_measurement_result_refs(
  const SupervisorTypeItem* supervisor_type,
  const wchar_t measurement_unique_ids[][64],
  int measurement_count,
  SupervisorTypeMeasurementResultRefs* out_result_refs)
{
  if (!out_result_refs || measurement_count <= 0) return;

  for (int i = 0; i < measurement_count; ++i) {
    out_result_refs[i].count = 0;
    for (int r = 0; r < MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS; ++r) {
      out_result_refs[i].items[r].source_measurement_unique_id[0] = L'\0';
      out_result_refs[i].items[r].result_id[0] = L'\0';
    }
  }

  if (!supervisor_type || !measurement_unique_ids) return;

  for (int i = 0; i < measurement_count; ++i) {
    const SupervisorTypeMeasurementConfig* cfg =
      supervisor_type_find_measurement_config(supervisor_type, measurement_unique_ids[i]);
    if (!cfg) continue;

    int ref_count = cfg->used_results.count;
    if (ref_count < 0) ref_count = 0;
    if (ref_count > MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS) {
      ref_count = MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS;
    }
    out_result_refs[i].count = ref_count;
    for (int r = 0; r < ref_count; ++r) {
      _snwprintf_s(out_result_refs[i].items[r].source_measurement_unique_id,
                   sizeof(out_result_refs[i].items[r].source_measurement_unique_id)
                     / sizeof(out_result_refs[i].items[r].source_measurement_unique_id[0]),
                   _TRUNCATE, L"%s", cfg->used_results.items[r].source_measurement_unique_id);
      _snwprintf_s(out_result_refs[i].items[r].result_id,
                   sizeof(out_result_refs[i].items[r].result_id)
                     / sizeof(out_result_refs[i].items[r].result_id[0]),
                   _TRUNCATE, L"%s", cfg->used_results.items[r].result_id);
    }
  }
}

void supervisor_type_init_measurement_algo_ids(
  const SupervisorTypeItem* supervisor_type,
  const wchar_t measurement_unique_ids[][64],
  int measurement_count,
  wchar_t out_algo_ids[][32],
  const wchar_t* fallback_algo_id)
{
  const wchar_t* fallback = (fallback_algo_id && fallback_algo_id[0] != L'\0')
                          ? fallback_algo_id
                          : L"mean_distance";
  if (!measurement_unique_ids || !out_algo_ids || measurement_count <= 0) return;
  for (int i = 0; i < measurement_count; ++i) {
    const wchar_t* algo_id = fallback;
    if (supervisor_type) {
      const wchar_t* resolved = supervisor_type_algo_for_measurement(supervisor_type, measurement_unique_ids[i]);
      if (resolved && resolved[0] != L'\0') {
        algo_id = resolved;
      }
    }
    _snwprintf_s(out_algo_ids[i], 32, _TRUNCATE, L"%s", algo_id);
  }
}
