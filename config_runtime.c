#include "config_runtime.h"
#include "recipe_runtime.h"
#include "yaml_runtime.h"
#include "app.h"

void config_set_defaults(AppConfig* cfg)
{
  _snwprintf_s(cfg->config.info.name, sizeof(cfg->config.info.name) / sizeof(wchar_t), _TRUNCATE, L"vision_app_config");
  _snwprintf_s(cfg->config.info.version, sizeof(cfg->config.info.version) / sizeof(wchar_t), _TRUNCATE, L"1.0");
  cfg->config.sim_cycle_ms = 750;
  _snwprintf_s(cfg->config.sim_image_folder, sizeof(cfg->config.sim_image_folder) / sizeof(wchar_t), _TRUNCATE, L"images");

  cfg->config.num_cameras = 3;
  cfg->config.machine_positions = 36;
  cfg->config.camera_backend = 0;
  cfg->config.plc_backend = 0;
  for (int i = 0; i < MAX_CAMERAS; ++i) {
    cfg->config.cameras[i].serial[0] = L'\0';
    cfg->config.cameras[i].width = 640;
    cfg->config.cameras[i].height = 480;
    cfg->config.cameras[i].frames_per_image = 1;
  }

  cfg->config.shifts[0].enabled = 1;
  cfg->config.shifts[1].enabled = 1;
  cfg->config.shifts[2].enabled = 1;
  cfg->config.shifts[0].start_hour = 6;
  cfg->config.shifts[1].start_hour = 14;
  cfg->config.shifts[2].start_hour = 22;
  cfg->config.shifts[0].start_min = 0;
  cfg->config.shifts[1].start_min = 0;
  cfg->config.shifts[2].start_min = 0;

  cfg->config.num_supervisors = 3;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    _snwprintf_s(cfg->config.supervisors[c].name,
                 sizeof(cfg->config.supervisors[c].name) / sizeof(wchar_t),
                 _TRUNCATE, L"Supervisor %d", c + 1);
    cfg->config.supervisors[c].camera_serial[0] = L'\0';
    cfg->config.supervisors[c].pair_index = -1;
    cfg->config.supervisors[c].gauge_import_enabled = 1;
    cfg->config.supervisors[c].position_offset = 0;
    cfg->config.supervisors[c].margin.x = 0;
    cfg->config.supervisors[c].margin.y = 0;
    cfg->config.supervisors[c].margin.w = 0;
    cfg->config.supervisors[c].margin.h = 0;
    cfg->config.supervisors[c].scale_factor = 1.0;
  }
  recipe_set_defaults(cfg);
}

static void parse_camera_backend(const char* val, int* out_backend)
{
  if (!val || !out_backend) return;
  if (_stricmp(val, "sim") == 0 || _stricmp(val, "simulation") == 0) *out_backend = 0;
  else if (_stricmp(val, "sapera") == 0) *out_backend = 1;
  else {
    int v = 0;
    if (yaml_parse_int(val, &v)) *out_backend = v;
  }
}

static void parse_plc_backend(const char* val, int* out_backend)
{
  if (!val || !out_backend) return;
  if (_stricmp(val, "sim") == 0 || _stricmp(val, "simulation") == 0) *out_backend = 0;
  else if (_stricmp(val, "hilscher") == 0 || _stricmp(val, "profinet") == 0) *out_backend = 1;
  else {
    int v = 0;
    if (yaml_parse_int(val, &v)) *out_backend = v;
  }
}

static int parse_yaml_file(const wchar_t* path, AppConfig* cfg)
{
  if (!path || !cfg) return 0;
  FILE* f = _wfopen(path, L"r");
  if (!f) return 0;

  enum {
    SEC_NONE = 0,
    SEC_CONFIG,
    SEC_SIMULATION,
    SEC_MACHINE,
    SEC_CAMERAS,
    SEC_SHIFTS,
    SEC_SUPERVISORS
  };

  int section = SEC_NONE;
  int in_camera_defaults = 0;
  int in_camera_list = 0;
  int camera_idx = -1;
  int shift_idx = -1;
  int sup_idx = -1;
  int camera_items_seen = 0;
  int supervisor_items_seen = 0;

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
      if (_stricmp(s, "config:") == 0) {
        section = SEC_CONFIG;
        in_camera_defaults = 0;
        in_camera_list = 0;
        continue;
      }
      if (_stricmp(s, "simulation:") == 0) {
        section = SEC_SIMULATION;
        in_camera_defaults = 0;
        in_camera_list = 0;
        continue;
      }
      if (_stricmp(s, "machine:") == 0) {
        section = SEC_MACHINE;
        in_camera_defaults = 0;
        in_camera_list = 0;
        continue;
      }
      if (_stricmp(s, "cameras:") == 0) {
        section = SEC_CAMERAS;
        in_camera_defaults = 0;
        in_camera_list = 0;
        continue;
      }
      if (_stricmp(s, "shifts:") == 0) {
        section = SEC_SHIFTS;
        shift_idx = -1;
        continue;
      }
      if (_stricmp(s, "supervisors:") == 0) {
        section = SEC_SUPERVISORS;
        sup_idx = -1;
        continue;
      }
    }

    if (section == SEC_CAMERAS && indent == 2) {
      if (_stricmp(s, "defaults:") == 0) {
        in_camera_defaults = 1;
        in_camera_list = 0;
        continue;
      }
      if (_stricmp(s, "list:") == 0) {
        in_camera_defaults = 0;
        in_camera_list = 1;
        camera_idx = -1;
        continue;
      }
    }

    if (section == SEC_SHIFTS && indent >= 2 && strncmp(s, "- ", 2) == 0) {
      shift_idx++;
      if (shift_idx >= MAX_SHIFTS) continue;
      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          if (_stricmp(key, "enabled") == 0) {
            int v = 0;
            if (yaml_parse_int(val, &v)) cfg->config.shifts[shift_idx].enabled = (v != 0);
          } else if (_stricmp(key, "start_hour") == 0) {
            int v = 0;
            if (yaml_parse_int(val, &v)) cfg->config.shifts[shift_idx].start_hour = v;
          } else if (_stricmp(key, "start_min") == 0) {
            int v = 0;
            if (yaml_parse_int(val, &v)) cfg->config.shifts[shift_idx].start_min = v;
          }
        }
      }
      continue;
    }

    if (section == SEC_SUPERVISORS && indent >= 2 && strncmp(s, "- ", 2) == 0) {
      sup_idx++;
      if (sup_idx >= MAX_SUPERVISORS) continue;
      supervisor_items_seen = sup_idx + 1;
      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          if (_stricmp(key, "name") == 0) {
            yaml_utf8_to_wide(val, cfg->config.supervisors[sup_idx].name,
                         sizeof(cfg->config.supervisors[sup_idx].name) / sizeof(wchar_t));
          } else if (_stricmp(key, "camera_serial") == 0) {
            yaml_utf8_to_wide(val, cfg->config.supervisors[sup_idx].camera_serial,
                         sizeof(cfg->config.supervisors[sup_idx].camera_serial) / sizeof(wchar_t));
          } else if (_stricmp(key, "pair_index") == 0) {
            int v = -1;
            if (yaml_parse_int(val, &v)) cfg->config.supervisors[sup_idx].pair_index = v;
          } else if (_stricmp(key, "gauge_import_enabled") == 0) {
            int v = 0;
            if (yaml_parse_int(val, &v)) cfg->config.supervisors[sup_idx].gauge_import_enabled = (v != 0);
          } else if (_stricmp(key, "position_offset") == 0) {
            int v = 0;
            if (yaml_parse_int(val, &v)) cfg->config.supervisors[sup_idx].position_offset = v;
          } else if (_stricmp(key, "margin_x") == 0) {
            yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.x);
          } else if (_stricmp(key, "margin_y") == 0) {
            yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.y);
          } else if (_stricmp(key, "margin_w") == 0) {
            yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.w);
          } else if (_stricmp(key, "margin_h") == 0) {
            yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.h);
          } else if (_stricmp(key, "scale_factor") == 0) {
            cfg->config.supervisors[sup_idx].scale_factor = strtod(val, NULL);
          }
        }
      }
      continue;
    }

    if (section == SEC_CAMERAS && in_camera_list && indent >= 4 && strncmp(s, "- ", 2) == 0) {
      camera_idx++;
      if (camera_idx >= MAX_CAMERAS) continue;
      camera_items_seen = camera_idx + 1;
      char* item = s + 2;
      yaml_trim(item);
      if (item[0]) {
        char* key = NULL;
        char* val = NULL;
        if (yaml_parse_key_value(item, &key, &val)) {
          if (_stricmp(key, "serial") == 0) {
            yaml_utf8_to_wide(val, cfg->config.cameras[camera_idx].serial,
                         sizeof(cfg->config.cameras[camera_idx].serial) / sizeof(wchar_t));
          } else if (_stricmp(key, "width") == 0) {
            yaml_parse_u32(val, &cfg->config.cameras[camera_idx].width);
          } else if (_stricmp(key, "height") == 0) {
            yaml_parse_u32(val, &cfg->config.cameras[camera_idx].height);
          } else if (_stricmp(key, "frames_per_image") == 0) {
            yaml_parse_u32(val, &cfg->config.cameras[camera_idx].frames_per_image);
          }
        }
      }
      continue;
    }

    char local[512];
    strncpy_s(local, sizeof(local), s, _TRUNCATE);
    char* key = NULL;
    char* val = NULL;
    if (!yaml_parse_key_value(local, &key, &val)) continue;

    if (section == SEC_CONFIG && indent >= 2) {
      if (_stricmp(key, "name") == 0) {
        yaml_utf8_to_wide(val, cfg->config.info.name, sizeof(cfg->config.info.name) / sizeof(cfg->config.info.name[0]));
        continue;
      }
      if (_stricmp(key, "version") == 0) {
        yaml_utf8_to_wide(val, cfg->config.info.version, sizeof(cfg->config.info.version) / sizeof(cfg->config.info.version[0]));
        continue;
      }
    }

    if (section == SEC_SIMULATION && indent >= 2) {
      if (_stricmp(key, "cycle_ms") == 0) {
        yaml_parse_int(val, &cfg->config.sim_cycle_ms);
        continue;
      }
      if (_stricmp(key, "image_folder") == 0) {
        yaml_utf8_to_wide(val, cfg->config.sim_image_folder, sizeof(cfg->config.sim_image_folder) / sizeof(wchar_t));
        continue;
      }
    }

    if (section == SEC_MACHINE && indent >= 2) {
      if (_stricmp(key, "num_cameras") == 0) {
        yaml_parse_int(val, &cfg->config.num_cameras);
        continue;
      }
      if (_stricmp(key, "num_supervisors") == 0) {
        yaml_parse_int(val, &cfg->config.num_supervisors);
        continue;
      }
      if (_stricmp(key, "positions") == 0) {
        yaml_parse_int(val, &cfg->config.machine_positions);
        continue;
      }
      if (_stricmp(key, "camera_backend") == 0) {
        parse_camera_backend(val, &cfg->config.camera_backend);
        continue;
      }
      if (_stricmp(key, "plc_backend") == 0) {
        parse_plc_backend(val, &cfg->config.plc_backend);
        continue;
      }
    }

    if (section == SEC_CAMERAS && in_camera_defaults && indent >= 4) {
      if (_stricmp(key, "width") == 0) {
        uint32_t v = 0;
        if (yaml_parse_u32(val, &v)) for (int i = 0; i < MAX_CAMERAS; ++i) cfg->config.cameras[i].width = v;
        continue;
      }
      if (_stricmp(key, "height") == 0) {
        uint32_t v = 0;
        if (yaml_parse_u32(val, &v)) for (int i = 0; i < MAX_CAMERAS; ++i) cfg->config.cameras[i].height = v;
        continue;
      }
      if (_stricmp(key, "frames_per_image") == 0) {
        uint32_t v = 0;
        if (yaml_parse_u32(val, &v)) for (int i = 0; i < MAX_CAMERAS; ++i) cfg->config.cameras[i].frames_per_image = v;
        continue;
      }
    }

    if (section == SEC_CAMERAS && in_camera_list && camera_idx >= 0 && camera_idx < MAX_CAMERAS && indent >= 6) {
      if (_stricmp(key, "serial") == 0) {
        yaml_utf8_to_wide(val, cfg->config.cameras[camera_idx].serial,
                     sizeof(cfg->config.cameras[camera_idx].serial) / sizeof(wchar_t));
      } else if (_stricmp(key, "width") == 0) {
        yaml_parse_u32(val, &cfg->config.cameras[camera_idx].width);
      } else if (_stricmp(key, "height") == 0) {
        yaml_parse_u32(val, &cfg->config.cameras[camera_idx].height);
      } else if (_stricmp(key, "frames_per_image") == 0) {
        yaml_parse_u32(val, &cfg->config.cameras[camera_idx].frames_per_image);
      }
      continue;
    }

    if (section == SEC_SHIFTS && shift_idx >= 0 && shift_idx < MAX_SHIFTS && indent >= 4) {
      if (_stricmp(key, "enabled") == 0) {
        int v = 0;
        if (yaml_parse_int(val, &v)) cfg->config.shifts[shift_idx].enabled = (v != 0);
      } else if (_stricmp(key, "start_hour") == 0) {
        int v = 0;
        if (yaml_parse_int(val, &v)) cfg->config.shifts[shift_idx].start_hour = v;
      } else if (_stricmp(key, "start_min") == 0) {
        int v = 0;
        if (yaml_parse_int(val, &v)) cfg->config.shifts[shift_idx].start_min = v;
      }
      continue;
    }

    if (section == SEC_SUPERVISORS && sup_idx >= 0 && sup_idx < MAX_SUPERVISORS && indent >= 4) {
      if (_stricmp(key, "name") == 0) {
        yaml_utf8_to_wide(val, cfg->config.supervisors[sup_idx].name,
                     sizeof(cfg->config.supervisors[sup_idx].name) / sizeof(wchar_t));
      } else if (_stricmp(key, "camera_serial") == 0) {
        yaml_utf8_to_wide(val, cfg->config.supervisors[sup_idx].camera_serial,
                     sizeof(cfg->config.supervisors[sup_idx].camera_serial) / sizeof(wchar_t));
      } else if (_stricmp(key, "pair_index") == 0) {
        int v = -1;
        if (yaml_parse_int(val, &v)) cfg->config.supervisors[sup_idx].pair_index = v;
      } else if (_stricmp(key, "gauge_import_enabled") == 0) {
        int v = 0;
        if (yaml_parse_int(val, &v)) cfg->config.supervisors[sup_idx].gauge_import_enabled = (v != 0);
      } else if (_stricmp(key, "position_offset") == 0) {
        int v = 0;
        if (yaml_parse_int(val, &v)) cfg->config.supervisors[sup_idx].position_offset = v;
      } else if (_stricmp(key, "margin_x") == 0) {
        yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.x);
      } else if (_stricmp(key, "margin_y") == 0) {
        yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.y);
      } else if (_stricmp(key, "margin_w") == 0) {
        yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.w);
      } else if (_stricmp(key, "margin_h") == 0) {
        yaml_parse_u32(val, &cfg->config.supervisors[sup_idx].margin.h);
      } else if (_stricmp(key, "scale_factor") == 0) {
        cfg->config.supervisors[sup_idx].scale_factor = strtod(val, NULL);
      }
      continue;
    }

  }

  fclose(f);

  if (camera_items_seen > 0) cfg->config.num_cameras = camera_items_seen;
  if (supervisor_items_seen > 0) cfg->config.num_supervisors = supervisor_items_seen;
  cfg->config.num_cameras = clamp_int(cfg->config.num_cameras, 1, MAX_CAMERAS);
  cfg->config.num_supervisors = clamp_int(cfg->config.num_supervisors, 1, MAX_SUPERVISORS);
  return 1;
}

int config_load(const wchar_t* path, AppConfig* cfg)
{
  return parse_yaml_file(path, cfg);
}

int config_save(const wchar_t* path, const AppConfig* cfg)
{
  if (!path || !cfg) return 0;

  wchar_t tmp_path[512];
  _snwprintf_s(tmp_path, sizeof(tmp_path) / sizeof(wchar_t), _TRUNCATE, L"%s.tmp", path);
  FILE* out = _wfopen(tmp_path, L"w");
  if (!out) return 0;

  int cam_count = clamp_int(cfg->config.num_cameras, 1, MAX_CAMERAS);

  int sup_count = clamp_int(cfg->config.num_supervisors, 1, MAX_SUPERVISORS);

  const char* cam_backend = (cfg->config.camera_backend == 1) ? "sapera" : "sim";
  const char* plc_backend = (cfg->config.plc_backend == 1) ? "hilscher" : "sim";

  fprintf(out, "config:\n");
  {
    char utf8[256];
    yaml_wide_to_utf8(cfg->config.info.name, utf8, sizeof(utf8));
    fprintf(out, "  name: \"%s\"\n", utf8);
    yaml_wide_to_utf8(cfg->config.info.version, utf8, sizeof(utf8));
    fprintf(out, "  version: \"%s\"\n", utf8);
  }

  fprintf(out, "\nsimulation:\n");
  fprintf(out, "  cycle_ms: %d\n", cfg->config.sim_cycle_ms);
  {
    char utf8[512];
    yaml_wide_to_utf8(cfg->config.sim_image_folder, utf8, sizeof(utf8));
    fprintf(out, "  image_folder: \"%s\"\n", utf8);
  }

  fprintf(out, "\nmachine:\n");
  fprintf(out, "  num_cameras: %d\n", cam_count);
  fprintf(out, "  num_supervisors: %d\n", sup_count);
  fprintf(out, "  positions: %d\n", cfg->config.machine_positions);
  fprintf(out, "  camera_backend: %s\n", cam_backend);
  fprintf(out, "  plc_backend: %s\n", plc_backend);

  fprintf(out, "\ncameras:\n");
  fprintf(out, "  defaults:\n");
  fprintf(out, "    width: %u\n", cfg->config.cameras[0].width);
  fprintf(out, "    height: %u\n", cfg->config.cameras[0].height);
  fprintf(out, "    frames_per_image: %u\n", cfg->config.cameras[0].frames_per_image);
  fprintf(out, "  list:\n");
  for (int i = 0; i < cam_count; ++i) {
    char utf8[256];
    yaml_wide_to_utf8(cfg->config.cameras[i].serial, utf8, sizeof(utf8));
    fprintf(out, "    - serial: \"%s\"\n", utf8);
    fprintf(out, "      width: %u\n", cfg->config.cameras[i].width);
    fprintf(out, "      height: %u\n", cfg->config.cameras[i].height);
    fprintf(out, "      frames_per_image: %u\n", cfg->config.cameras[i].frames_per_image);
  }

  fprintf(out, "\nshifts:\n");
  for (int i = 0; i < MAX_SHIFTS; ++i) {
    fprintf(out, "  - enabled: %d\n", cfg->config.shifts[i].enabled ? 1 : 0);
    fprintf(out, "    start_hour: %d\n", cfg->config.shifts[i].start_hour);
    fprintf(out, "    start_min: %d\n", cfg->config.shifts[i].start_min);
  }

  fprintf(out, "\nsupervisors:\n");
  for (int i = 0; i < sup_count; ++i) {
    char utf8[256];
    yaml_wide_to_utf8(cfg->config.supervisors[i].name, utf8, sizeof(utf8));
    fprintf(out, "  - name: \"%s\"\n", utf8);
    yaml_wide_to_utf8(cfg->config.supervisors[i].camera_serial, utf8, sizeof(utf8));
    fprintf(out, "    camera_serial: \"%s\"\n", utf8);
    fprintf(out, "    pair_index: %d\n", cfg->config.supervisors[i].pair_index);
    fprintf(out, "    gauge_import_enabled: %d\n", cfg->config.supervisors[i].gauge_import_enabled ? 1 : 0);
    fprintf(out, "    position_offset: %d\n", cfg->config.supervisors[i].position_offset);
    fprintf(out, "    margin_x: %u\n", cfg->config.supervisors[i].margin.x);
    fprintf(out, "    margin_y: %u\n", cfg->config.supervisors[i].margin.y);
    fprintf(out, "    margin_w: %u\n", cfg->config.supervisors[i].margin.w);
    fprintf(out, "    margin_h: %u\n", cfg->config.supervisors[i].margin.h);
    fprintf(out, "    scale_factor: %.12g\n", cfg->config.supervisors[i].scale_factor);
  }

  fclose(out);
  if (!MoveFileExW(tmp_path, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
    DeleteFileW(tmp_path);
    return 0;
  }
  return 1;
}

int config_save_supervisor_scale_factors(const wchar_t* path, const AppConfig* cfg)
{
  return config_save(path, cfg);
}

int config_supervisor_pair_member_count(const ConfigInfo* cfg, int supervisor_index)
{
  if (!cfg) return 0;

  int sup_count = clamp_int(cfg->num_supervisors, 0, MAX_SUPERVISORS);
  if (supervisor_index < 0 || supervisor_index >= sup_count) return 0;

  int pair_index = cfg->supervisors[supervisor_index].pair_index;
  if (pair_index < 0) return 0;

  int members = 0;
  for (int i = 0; i < sup_count; ++i) {
    if (cfg->supervisors[i].pair_index == pair_index) {
      members += 1;
    }
  }
  return members;
}

int config_supervisor_is_paired(const ConfigInfo* cfg, int supervisor_index)
{
  return (config_supervisor_pair_member_count(cfg, supervisor_index) >= 2) ? 1 : 0;
}





