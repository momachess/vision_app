#include "recipe_runtime.h"
#include "algo_registry.h"
#include "yaml_runtime.h"
#include "app.h"
#include "supervisor_types.h"

static int parse_active_flag(const char* val, int* out)
{
  if (!val || !out) return 0;
  if (_stricmp(val, "active") == 0 || _stricmp(val, "enabled") == 0 ||
      _stricmp(val, "true") == 0 || strcmp(val, "1") == 0) {
    *out = 1;
    return 1;
  }
  if (_stricmp(val, "inactive") == 0 || _stricmp(val, "disabled") == 0 ||
      _stricmp(val, "false") == 0 || strcmp(val, "0") == 0) {
    *out = 0;
    return 1;
  }
  return 0;
}

static void parse_measurement_field(MeasurementDef* meas, const char* key, const char* val)
{
  if (!meas || !key || !val) return;
  if (_stricmp(key, "unique_id") == 0) {
    yaml_utf8_to_wide(val,
                      meas->unique_id,
                      sizeof(meas->unique_id) / sizeof(meas->unique_id[0]));
  } else if (_stricmp(key, "id") == 0 || _stricmp(key, "name") == 0) {
    yaml_utf8_to_wide(val, meas->name, MAX_MEAS_ID);
  } else if (_stricmp(key, "roi_x") == 0) {
    int v = 0;
    if (yaml_parse_int(val, &v)) meas->p.roi.x = v;
  } else if (_stricmp(key, "roi_y") == 0) {
    int v = 0;
    if (yaml_parse_int(val, &v)) meas->p.roi.y = v;
  } else if (_stricmp(key, "roi_w") == 0) {
    int v = 0;
    if (yaml_parse_int(val, &v)) meas->p.roi.w = v;
  } else if (_stricmp(key, "roi_h") == 0) {
    int v = 0;
    if (yaml_parse_int(val, &v)) meas->p.roi.h = v;
  } else if (_stricmp(key, "min") == 0) {
    meas->p.min = strtod(val, NULL);
  } else if (_stricmp(key, "max") == 0) {
    meas->p.max = strtod(val, NULL);
  }
}

static int parse_recipe_field(RecipeInfo* recipe, const char* key, const char* val)
{
  if (!recipe || !key || !val) return 0;
  if (_stricmp(key, "name") == 0) {
    yaml_utf8_to_wide(val, recipe->info.name, sizeof(recipe->info.name) / sizeof(recipe->info.name[0]));
    return 1;
  }
  if (_stricmp(key, "version") == 0) {
    yaml_utf8_to_wide(val, recipe->info.version, sizeof(recipe->info.version) / sizeof(recipe->info.version[0]));
    return 1;
  }
  if (_stricmp(key, "supervisor_type") == 0 || _stricmp(key, "supervisor_type_unique_id") == 0) {
    yaml_utf8_to_wide(val,
                      recipe->info.supervisor_type_unique_id,
                      sizeof(recipe->info.supervisor_type_unique_id) / sizeof(recipe->info.supervisor_type_unique_id[0]));
    return 1;
  }
  return 0;
}

static int parse_inspection_field(RecipeInfo* recipe, const char* key, const char* val)
{
  if (!recipe || !key || !val) return 0;
  if (_stricmp(key, "threshold_intensity") == 0) {
    yaml_parse_u32(val, &recipe->threshold_intensity);
    if (recipe->threshold_intensity > 100) recipe->threshold_intensity = 100;
    return 1;
  }
  return 0;
}

static int parse_measure_list(const char* val,
                              SupervisorMeasurementDef out_meas[MAX_MEASUREMENTS])
{
  if (!val || val[0] == '\0') return 0;

  char buf[512];
  strncpy_s(buf, sizeof(buf), val, _TRUNCATE);

  int count = 0;
  char* ctx = NULL;
  char* token = strtok_s(buf, ",", &ctx);
  while (token && count < MAX_MEASUREMENTS) {
    yaml_trim(token);
    if (token[0] != '\0') {
      yaml_unquote(token);
      yaml_utf8_to_wide(token, out_meas[count].unique_id, sizeof(out_meas[count].unique_id) / sizeof(out_meas[count].unique_id[0]));
      out_meas[count].status = 1;
      out_meas[count].rejection = 1;
      count++;
    }
    token = strtok_s(NULL, ",", &ctx);
  }
  return count;
}

static int parse_supervisor_field(SupervisorDef* sup,
                                  const char* key,
                                  const char* val,
                                  int* sup_in_measurements,
                                  int* sup_meas_idx)
{
  if (!sup || !key || !val || !sup_in_measurements || !sup_meas_idx) return 0;
  if (_stricmp(key, "ref_enabled") == 0) {
    int v = 0;
    *sup_in_measurements = 0;
    *sup_meas_idx = -1;
    if (yaml_parse_int(val, &v)) sup->ref_enabled = (v != 0);
    return 1;
  }
  if (_stricmp(key, "ref_type") == 0) {
    *sup_in_measurements = 0;
    *sup_meas_idx = -1;
    if (_stricmp(val, "vial") == 0 || _stricmp(val, "vial_top_center") == 0) sup->ref_type = REF_VIAL;
    else sup->ref_type = REF_NONE;
    return 1;
  }
  if (_stricmp(key, "ref_row_offset") == 0) {
    *sup_in_measurements = 0;
    *sup_meas_idx = -1;
    yaml_parse_u32(val, &sup->ref_row_offset);
    return 1;
  }
  if (_stricmp(key, "measurements") == 0) {
    if (val[0] == '\0') {
      sup->num_meas = 0;
      *sup_in_measurements = 1;
      *sup_meas_idx = -1;
    } else {
      sup->num_meas = parse_measure_list(val, sup->meas);
      *sup_in_measurements = 0;
      *sup_meas_idx = -1;
    }
    return 1;
  }
  return 0;
}

static int parse_supervisor_measurement_field(SupervisorMeasurementDef* meas, const char* key, const char* val)
{
  if (!meas || !key || !val) return 0;
  if (_stricmp(key, "unique_id") == 0) {
    yaml_utf8_to_wide(val, meas->unique_id, sizeof(meas->unique_id) / sizeof(meas->unique_id[0]));
    return 1;
  }
  if (_stricmp(key, "status") == 0) {
    parse_active_flag(val, &meas->status);
    return 1;
  }
  if (_stricmp(key, "rejection") == 0) {
    parse_active_flag(val, &meas->rejection);
    return 1;
  }
  return 0;
}

static int parse_gauge_field(GaugeDef* gauge, const char* key, const char* val)
{
  if (!gauge || !key || !val) return 0;
  if (_stricmp(key, "name") == 0) {
    yaml_utf8_to_wide(val, gauge->name, sizeof(gauge->name) / sizeof(gauge->name[0]));
    return 1;
  }
  if (_stricmp(key, "enabled") == 0 || _stricmp(key, "status") == 0) {
    if (!parse_active_flag(val, &gauge->enabled)) {
      int v = 0;
      if (yaml_parse_int(val, &v)) gauge->enabled = (v != 0);
    }
    return 1;
  }
  return 0;
}

static int find_meas_index_by_unique_id(const AppConfig* cfg, const wchar_t* unique_id)
{
  if (!cfg || !unique_id || unique_id[0] == L'\0') return -1;
  for (int i = 0; i < cfg->recipe.num_measurements; ++i) {
    if (_wcsicmp(cfg->recipe.meas[i].unique_id, unique_id) == 0) return i;
  }
  return -1;
}

static const StandardMeasurementItem* find_standard_measurement_by_unique_id(const wchar_t* unique_id)
{
  if (!unique_id || unique_id[0] == L'\0') return NULL;
  int count = g_standard_measurements.count;
  if (count < 0) count = 0;
  if (count > MAX_MEASUREMENTS) count = MAX_MEASUREMENTS;
  for (int i = 0; i < count; ++i) {
    if (_wcsicmp(g_standard_measurements.items[i].unique_id, unique_id) == 0) {
      return &g_standard_measurements.items[i];
    }
  }
  return NULL;
}

static void resolve_measurement_algos(AppConfig* cfg)
{
  const SupervisorTypeItem* st = NULL;
  wchar_t measurement_unique_ids[MAX_MEASUREMENTS][64] = {0};
  wchar_t measurement_algo_ids[MAX_MEASUREMENTS][32] = {0};
  int measurement_count = cfg->recipe.num_measurements;
  if (measurement_count > MAX_MEASUREMENTS) measurement_count = MAX_MEASUREMENTS;
  for (int i = 0; i < measurement_count; ++i) {
    _snwprintf_s(measurement_unique_ids[i],
                 sizeof(measurement_unique_ids[i]) / sizeof(measurement_unique_ids[i][0]),
                 _TRUNCATE, L"%s", cfg->recipe.meas[i].unique_id);
  }

  if (cfg->recipe.info.supervisor_type_unique_id[0] != L'\0') {
    st = supervisor_type_find_by_unique_id(cfg->recipe.info.supervisor_type_unique_id);
  }
  if (!st && measurement_count > 0) {
    st = supervisor_type_find_by_measurement_unique_ids(measurement_unique_ids, measurement_count);
    if (st) {
      _snwprintf_s(cfg->recipe.info.supervisor_type_unique_id,
                   sizeof(cfg->recipe.info.supervisor_type_unique_id) / sizeof(cfg->recipe.info.supervisor_type_unique_id[0]),
                   _TRUNCATE, L"%s", st->unique_id);
    }
  }
  supervisor_type_init_measurement_algo_ids(st,
                                            measurement_unique_ids,
                                            measurement_count,
                                            measurement_algo_ids,
                                            L"mean_distance");

  for (int m = 0; m < cfg->recipe.num_measurements && m < MAX_MEASUREMENTS; ++m) {
    const StandardMeasurementItem* sm = NULL;
    if (cfg->recipe.meas[m].unique_id[0] != L'\0') {
      sm = find_standard_measurement_by_unique_id(cfg->recipe.meas[m].unique_id);
    }
    if (cfg->recipe.meas[m].name[0] == L'\0' && cfg->recipe.meas[m].unique_id[0] != L'\0') {
      const wchar_t* name = (sm && sm->name[0] != L'\0') ? sm->name : cfg->recipe.meas[m].unique_id;
      _snwprintf_s(cfg->recipe.meas[m].name,
                   sizeof(cfg->recipe.meas[m].name) / sizeof(cfg->recipe.meas[m].name[0]),
                   _TRUNCATE, L"%s", name);
    }
    _snwprintf_s(cfg->recipe.meas[m].p.algo_id,
                 sizeof(cfg->recipe.meas[m].p.algo_id) / sizeof(cfg->recipe.meas[m].p.algo_id[0]),
                 _TRUNCATE, L"%s", measurement_algo_ids[m][0] ? measurement_algo_ids[m] : L"mean_distance");
    cfg->recipe.meas[m].limit_mode = sm ? sm->limit_mode : LIMIT_MODE_BOTH;
    cfg->recipe.meas[m].algo_fn = algo_fn_from_id(cfg->recipe.meas[m].p.algo_id);
  }
}

static void resolve_supervisor_measurements(AppConfig* cfg)
{
  for (int c = 0; c < cfg->config.num_supervisors && c < MAX_SUPERVISORS; ++c) {
    int out = 0;
    int in = cfg->recipe.supervisors[c].num_meas;
    if (in > MAX_MEASUREMENTS) in = MAX_MEASUREMENTS;
    for (int m = 0; m < in; ++m) {
      int status = cfg->recipe.supervisors[c].meas[m].status ? 1 : 0;
      int rejection = cfg->recipe.supervisors[c].meas[m].rejection ? 1 : 0;
      const wchar_t* unique_id = cfg->recipe.supervisors[c].meas[m].unique_id;
      if (!status) continue;
      if (unique_id[0] == L'\0') continue;
      int idx = find_meas_index_by_unique_id(cfg, unique_id);
      if (idx >= 0 && out < MAX_MEASUREMENTS) {
        cfg->recipe.supervisors[c].meas[out].idx = idx;
        cfg->recipe.supervisors[c].meas[out].status = 1;
        cfg->recipe.supervisors[c].meas[out].rejection = rejection;
        _snwprintf_s(cfg->recipe.supervisors[c].meas[out].unique_id,
                     sizeof(cfg->recipe.supervisors[c].meas[out].unique_id) / sizeof(cfg->recipe.supervisors[c].meas[out].unique_id[0]),
                     _TRUNCATE, L"%s", unique_id);
        out++;
      }
    }
    cfg->recipe.supervisors[c].num_meas = out;
    for (int m = out; m < MAX_MEASUREMENTS; ++m) {
      cfg->recipe.supervisors[c].meas[m].idx = -1;
      cfg->recipe.supervisors[c].meas[m].status = 0;
      cfg->recipe.supervisors[c].meas[m].rejection = 0;
      cfg->recipe.supervisors[c].meas[m].unique_id[0] = L'\0';
    }
  }
}

void recipe_init_measurement_result_refs_for_session_recipe(AppConfig* cfg)
{
  if (!cfg) return;

  int measurement_count = cfg->recipe.num_measurements;
  if (measurement_count < 0) measurement_count = 0;
  if (measurement_count > MAX_MEASUREMENTS) measurement_count = MAX_MEASUREMENTS;

  for (int i = 0; i < MAX_MEASUREMENTS; ++i) {
    cfg->recipe.meas[i].used_results.count = 0;
    for (int r = 0; r < MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS; ++r) {
      cfg->recipe.meas[i].used_results.items[r].source_measurement_unique_id[0] = L'\0';
      cfg->recipe.meas[i].used_results.items[r].result_id[0] = L'\0';
    }
  }

  if (measurement_count <= 0) return;
  if (cfg->recipe.info.supervisor_type_unique_id[0] == L'\0') return;

  const SupervisorTypeItem* st =
    supervisor_type_find_by_unique_id(cfg->recipe.info.supervisor_type_unique_id);
  if (!st) return;

  wchar_t measurement_unique_ids[MAX_MEASUREMENTS][64] = {0};
  SupervisorTypeMeasurementResultRefs result_refs[MAX_MEASUREMENTS] = {0};

  for (int i = 0; i < measurement_count; ++i) {
    _snwprintf_s(measurement_unique_ids[i],
                 sizeof(measurement_unique_ids[i]) / sizeof(measurement_unique_ids[i][0]),
                 _TRUNCATE, L"%s", cfg->recipe.meas[i].unique_id);
  }

  supervisor_type_init_measurement_result_refs(st,
                                               measurement_unique_ids,
                                               measurement_count,
                                               result_refs);

  for (int i = 0; i < measurement_count; ++i) {
    cfg->recipe.meas[i].used_results = result_refs[i];
  }
}

void recipe_set_defaults(AppConfig* cfg)
{
  for (int s = 0; s < MAX_SUPERVISORS; ++s) {
    cfg->recipe.supervisors[s].ref_enabled = 0;
    cfg->recipe.supervisors[s].ref_type = REF_NONE;
    cfg->recipe.supervisors[s].ref_row_offset = 0;
    cfg->recipe.supervisors[s].num_meas = 0;
    for (int m = 0; m < MAX_MEASUREMENTS; ++m) {
      cfg->recipe.supervisors[s].meas[m].idx = -1;
      cfg->recipe.supervisors[s].meas[m].status = 0;
      cfg->recipe.supervisors[s].meas[m].rejection = 0;
      cfg->recipe.supervisors[s].meas[m].unique_id[0] = L'\0';
    }
  }

  _snwprintf_s(cfg->recipe.info.name, sizeof(cfg->recipe.info.name) / sizeof(wchar_t), _TRUNCATE, L"default_recipe");
  _snwprintf_s(cfg->recipe.info.version, sizeof(cfg->recipe.info.version) / sizeof(wchar_t), _TRUNCATE, L"1.0");
  cfg->recipe.info.supervisor_type_unique_id[0] = L'\0';
  cfg->recipe.threshold_intensity = 90;

  cfg->recipe.num_measurements = 0;
  for (int m = 0; m < MAX_MEASUREMENTS; ++m) {
    cfg->recipe.meas[m].unique_id[0] = L'\0';
    cfg->recipe.meas[m].name[0] = L'\0';
    cfg->recipe.meas[m].limit_mode = LIMIT_MODE_BOTH;
    _snwprintf_s(cfg->recipe.meas[m].p.algo_id,
                 sizeof(cfg->recipe.meas[m].p.algo_id) / sizeof(cfg->recipe.meas[m].p.algo_id[0]),
                 _TRUNCATE, L"mean_distance");
    cfg->recipe.meas[m].algo_fn = algo_fn_from_id(cfg->recipe.meas[m].p.algo_id);
    cfg->recipe.meas[m].used_results.count = 0;
    for (int r = 0; r < MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS; ++r) {
      cfg->recipe.meas[m].used_results.items[r].source_measurement_unique_id[0] = L'\0';
      cfg->recipe.meas[m].used_results.items[r].result_id[0] = L'\0';
    }
    cfg->recipe.meas[m].p.roi.x = 0;
    cfg->recipe.meas[m].p.roi.y = 0;
    cfg->recipe.meas[m].p.roi.w = 0;
    cfg->recipe.meas[m].p.roi.h = 0;
    cfg->recipe.meas[m].p.min = 0.0;
    cfg->recipe.meas[m].p.max = 0.0;
  }

  cfg->recipe.num_gauges = MAX_GAUGES;
  for (int g = 0; g < MAX_GAUGES; ++g) {
    cfg->recipe.gauges[g].enabled = 0;
    _snwprintf_s(cfg->recipe.gauges[g].name,
                 sizeof(cfg->recipe.gauges[g].name) / sizeof(cfg->recipe.gauges[g].name[0]),
                 _TRUNCATE, L"Gauge %d", g + 1);
  }
}

int recipe_load(const wchar_t* path, AppConfig* cfg)
{
  if (!path || !cfg) return 0;

  FILE* f = _wfopen(path, L"r");
  if (!f) return 0;

  enum {
    SEC_NONE = 0,
    SEC_RECIPE,
    SEC_INSPECTION,
    SEC_MEASUREMENTS,
    SEC_GAUGES,
    SEC_SUPERVISORS
  };

  int section = SEC_NONE;
  int meas_idx = -1;
  int gauge_idx = -1;
  int sup_idx = -1;
  int sup_meas_idx = -1;
  int sup_in_measurements = 0;

  char line[512];
  while (fgets(line, sizeof(line), f)) {
    char* hash = strchr(line, '#');
    if (hash) *hash = '\0';
    if (line[0] == '\0') continue;

    int indent = yaml_count_indent(line);
    char* s = line;
    while (*s == ' ' || *s == '\t') ++s;
    yaml_trim(s);
    if (s[0] == '\0') continue;

    if (indent == 0) {
      if (_stricmp(s, "recipe:") == 0) {
        section = SEC_RECIPE;
        continue;
      }
      if (_stricmp(s, "inspection:") == 0) {
        section = SEC_INSPECTION;
        continue;
      }
      if (_stricmp(s, "measurements:") == 0) {
        section = SEC_MEASUREMENTS;
        meas_idx = -1;
        continue;
      }
      if (_stricmp(s, "gauges:") == 0) {
        section = SEC_GAUGES;
        gauge_idx = -1;
        continue;
      }
      if (_stricmp(s, "supervisors:") == 0) {
        section = SEC_SUPERVISORS;
        sup_idx = -1;
        sup_meas_idx = -1;
        sup_in_measurements = 0;
        continue;
      }
    }

    if (section == SEC_MEASUREMENTS && indent >= 2 && strncmp(s, "- ", 2) == 0) {
      meas_idx++;
      if (meas_idx >= MAX_MEASUREMENTS) continue;
      if (meas_idx + 1 > cfg->recipe.num_measurements) cfg->recipe.num_measurements = meas_idx + 1;
      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          parse_measurement_field(&cfg->recipe.meas[meas_idx], key, val);
        }
      }
      continue;
    }

    if (section == SEC_GAUGES && indent >= 2 && strncmp(s, "- ", 2) == 0) {
      gauge_idx++;
      if (gauge_idx >= MAX_GAUGES) continue;
      if (gauge_idx + 1 > cfg->recipe.num_gauges) cfg->recipe.num_gauges = gauge_idx + 1;
      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          (void)parse_gauge_field(&cfg->recipe.gauges[gauge_idx], key, val);
        }
      }
      continue;
    }

    if (section == SEC_SUPERVISORS && indent == 2 && strncmp(s, "- ", 2) == 0) {
      sup_idx++;
      sup_meas_idx = -1;
      sup_in_measurements = 0;
      if (sup_idx >= MAX_SUPERVISORS) continue;
      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          (void)parse_supervisor_field(&cfg->recipe.supervisors[sup_idx], key, val,
                                       &sup_in_measurements, &sup_meas_idx);
        }
      }
      continue;
    }

    if (section == SEC_SUPERVISORS && sup_in_measurements && sup_idx >= 0 &&
        sup_idx < MAX_SUPERVISORS && indent >= 4 && strncmp(s, "- ", 2) == 0) {
      sup_meas_idx++;
      if (sup_meas_idx >= MAX_MEASUREMENTS) continue;
      cfg->recipe.supervisors[sup_idx].meas[sup_meas_idx].unique_id[0] = L'\0';
      cfg->recipe.supervisors[sup_idx].meas[sup_meas_idx].status = 1;
      cfg->recipe.supervisors[sup_idx].meas[sup_meas_idx].rejection = 1;
      if (sup_meas_idx + 1 > cfg->recipe.supervisors[sup_idx].num_meas) {
        cfg->recipe.supervisors[sup_idx].num_meas = sup_meas_idx + 1;
      }

      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          (void)parse_supervisor_measurement_field(&cfg->recipe.supervisors[sup_idx].meas[sup_meas_idx], key, val);
        }
      }
      continue;
    }

    char local[512];
    strncpy_s(local, sizeof(local), s, _TRUNCATE);
    char* key = NULL;
    char* val = NULL;
    if (!yaml_parse_key_value(local, &key, &val)) continue;

    if (section == SEC_RECIPE && indent >= 2) {
      if (parse_recipe_field(&cfg->recipe, key, val)) continue;
    }

    if (section == SEC_INSPECTION && indent >= 2) {
      if (parse_inspection_field(&cfg->recipe, key, val)) continue;
    }

    if (section == SEC_MEASUREMENTS && meas_idx >= 0 && meas_idx < MAX_MEASUREMENTS && indent >= 4) {
      parse_measurement_field(&cfg->recipe.meas[meas_idx], key, val);
      continue;
    }

    if (section == SEC_GAUGES && gauge_idx >= 0 && gauge_idx < MAX_GAUGES && indent >= 4) {
      (void)parse_gauge_field(&cfg->recipe.gauges[gauge_idx], key, val);
      continue;
    }

    if (section == SEC_SUPERVISORS && sup_idx >= 0 && sup_idx < MAX_SUPERVISORS && indent >= 4) {
      if (parse_supervisor_field(&cfg->recipe.supervisors[sup_idx], key, val, &sup_in_measurements, &sup_meas_idx)) {
        continue;
      }
      if (sup_in_measurements && sup_meas_idx >= 0 && indent >= 6) {
        (void)parse_supervisor_measurement_field(&cfg->recipe.supervisors[sup_idx].meas[sup_meas_idx], key, val);
      }
      continue;
    }
  }

  fclose(f);
  resolve_measurement_algos(cfg);
  resolve_supervisor_measurements(cfg);
  recipe_init_measurement_result_refs_for_session_recipe(cfg);
  return 1;
}

int recipe_write_new(const wchar_t* path,
                     const wchar_t* recipe_name,
                     const wchar_t* supervisor_type_unique_id,
                     const AppConfig* cfg)
{
  if (!path || !recipe_name || !supervisor_type_unique_id || !cfg) return 0;

  const SupervisorTypeItem* st = supervisor_type_find_by_unique_id(supervisor_type_unique_id);
  if (!st || st->num_measurements <= 0) return 0;

  FILE* f = _wfopen(path, L"w");
  if (!f) return 0;

  fwprintf(f, L"recipe:\n");
  fwprintf(f, L"  name: \"%s\"\n", recipe_name);
  fwprintf(f, L"  version: \"1.0\"\n");
  fwprintf(f, L"  supervisor_type: \"%s\"\n", supervisor_type_unique_id);
  fwprintf(f, L"\n");
  fwprintf(f, L"inspection:\n");
  fwprintf(f, L"  threshold_intensity: 90\n");
  fwprintf(f, L"\n");
  fwprintf(f, L"measurements:\n");
  for (int i = 0; i < st->num_measurements && i < MAX_MEASUREMENTS; ++i) {
    const wchar_t* uid = st->measurements[i].measurement_unique_id;
    const StandardMeasurementItem* sm = find_standard_measurement_by_unique_id(uid);
    const wchar_t* meas_name = (sm && sm->name[0]) ? sm->name : uid;
    fwprintf(f, L"  - unique_id: \"%s\"\n", uid);
    fwprintf(f, L"    id: \"%s\"\n", meas_name);
    fwprintf(f, L"    roi_x: 0\n");
    fwprintf(f, L"    roi_y: 0\n");
    fwprintf(f, L"    roi_w: 0\n");
    fwprintf(f, L"    roi_h: 0\n");
    fwprintf(f, L"    min: 0\n");
    fwprintf(f, L"    max: 0\n");
  }
  fwprintf(f, L"\n");
  fwprintf(f, L"gauges:\n");
  for (int g = 0; g < MAX_GAUGES; ++g) {
    fwprintf(f, L"  - name: \"Gauge %d\"\n", g + 1);
    fwprintf(f, L"    enabled: 0\n");
  }
  fwprintf(f, L"\n");

  int sup_count = cfg->config.num_supervisors;
  if (sup_count < 1) sup_count = 1;
  if (sup_count > MAX_SUPERVISORS) sup_count = MAX_SUPERVISORS;
  fwprintf(f, L"supervisors:\n");
  for (int s = 0; s < sup_count; ++s) {
    fwprintf(f, L"  - ref_enabled: 0\n");
    fwprintf(f, L"    ref_type: none\n");
    fwprintf(f, L"    ref_row_offset: 0\n");
    fwprintf(f, L"    measurements:\n");
    for (int i = 0; i < st->num_measurements && i < MAX_MEASUREMENTS; ++i) {
      const wchar_t* uid = st->measurements[i].measurement_unique_id;
      fwprintf(f, L"      - unique_id: \"%s\"\n", uid);
      fwprintf(f, L"        status: inactive\n");
      fwprintf(f, L"        rejection: inactive\n");
    }
  }

  fclose(f);
  return 1;
}





