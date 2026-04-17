#include "batch_certificate.h"
#include "app.h"
#include "config.h"

static void batch_certificate_write_csv(BatchCertificateRuntimeState* cert, const wchar_t* report_path);
static void batch_certificate_on_open(BatchCertificateRuntimeState* cert, const wchar_t* batch_code, const wchar_t* recipe_name);
static int batch_certificate_parse_state_line(BatchCertificateRuntimeState* cert, const wchar_t* key, const wchar_t* val);
static void batch_certificate_write_state(FILE* f, const BatchCertificateRuntimeState* cert);

void batch_certificate_reset(BatchCertificateRuntimeState* cert)
{
  if (!cert) return;
  memset(cert, 0, sizeof(*cert));
}

static int clamp_measurement_count(int n)
{
  if (n < 0) return 0;
  if (n > MAX_MEASUREMENTS) return MAX_MEASUREMENTS;
  return n;
}

static int get_recipe_measurement_count(void)
{
  return clamp_measurement_count(g_cfg.recipe.num_measurements);
}

static void init_measurement_records_from_recipe(BatchCertificateRuntimeState* cert)
{
  if (!cert) return;
  int n = get_recipe_measurement_count();
  for (int i = 0; i < MAX_MEASUREMENTS; ++i) {
    cert->meas[i].name[0] = L'\0';
    cert->meas[i].samples = 0;
    cert->meas[i].pass = 0;
    cert->meas[i].fail = 0;
    cert->meas[i].sum = 0.0;
    cert->meas[i].min = 0.0;
    cert->meas[i].max = 0.0;
  }
  for (int i = 0; i < n; ++i) {
    _snwprintf_s(cert->meas[i].name, sizeof(cert->meas[i].name) / sizeof(wchar_t), _TRUNCATE,
                 L"%s", g_cfg.recipe.meas[i].name[0] ? g_cfg.recipe.meas[i].name : g_cfg.recipe.meas[i].unique_id);
  }
}

static void write_measurement_data(FILE* f, const BatchCertificateRuntimeState* cert)
{
  if (!f || !cert) return;
  fwprintf(f, L"measurement,samples,pass,fail,avg,min,max\n");
  for (int i = 0; i < MAX_MEASUREMENTS; ++i) {
    const BatchCertificateMeasurementRecord* r = &cert->meas[i];
    if (r->name[0] == L'\0') continue;
    double avg = (r->samples > 0) ? (r->sum / (double)r->samples) : 0.0;
    double minv = (r->samples > 0) ? r->min : 0.0;
    double maxv = (r->samples > 0) ? r->max : 0.0;
    fwprintf(f, L"%s,%llu,%llu,%llu,%.6f,%.6f,%.6f\n",
             r->name,
             (unsigned long long)r->samples,
             (unsigned long long)r->pass,
             (unsigned long long)r->fail,
             avg,
             minv,
             maxv);
  }
  fwprintf(f, L"\n");
}

static void make_batch_open_date(wchar_t* out, size_t out_count)
{
  SYSTEMTIME st;
  if (!out || out_count == 0) return;
  GetLocalTime(&st);
  _snwprintf_s(out, out_count, _TRUNCATE, L"%04u-%02u-%02u %02u:%02u:%02u",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

void batch_certificate_on_open(BatchCertificateRuntimeState* cert, const wchar_t* batch_code, const wchar_t* recipe_name)
{
  if (!cert) return;
  init_measurement_records_from_recipe(cert);
  _snwprintf_s(cert->batch_code, sizeof(cert->batch_code) / sizeof(wchar_t), _TRUNCATE,
               L"%s", batch_code ? batch_code : L"");
  _snwprintf_s(cert->recipe_code, sizeof(cert->recipe_code) / sizeof(wchar_t), _TRUNCATE,
               L"%s", recipe_name ? recipe_name : L"");
  make_batch_open_date(cert->open_date, sizeof(cert->open_date) / sizeof(wchar_t));
}

static void sanitize_file_component(const wchar_t* src, wchar_t* dst, size_t dst_count)
{
  if (!dst || dst_count == 0) return;
  dst[0] = L'\0';
  if (!src) return;
  size_t out = 0;
  for (size_t i = 0; src[i] != L'\0' && out + 1 < dst_count; ++i) {
    wchar_t c = src[i];
    if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    dst[out++] = c;
  }
  dst[out] = L'\0';
  if (dst[0] == L'\0') _snwprintf_s(dst, dst_count, _TRUNCATE, L"batch");
}

static void build_report_path_with_batch_code(const wchar_t* base_path,
                                              const wchar_t* batch_code,
                                              wchar_t* out_path,
                                              size_t out_count)
{
  if (!base_path || !batch_code || !out_path || out_count == 0) return;
  out_path[0] = L'\0';

  const wchar_t* slash1 = wcsrchr(base_path, L'\\');
  const wchar_t* slash2 = wcsrchr(base_path, L'/');
  const wchar_t* slash = slash1;
  if (slash2 && (!slash || slash2 > slash)) slash = slash2;
  const wchar_t* file = slash ? slash + 1 : base_path;
  const wchar_t* dot = wcsrchr(file, L'.');

  wchar_t dir[MAX_PATH] = L"";
  wchar_t stem[128] = L"batch_certificate";
  wchar_t ext[32] = L".txt";
  wchar_t safe_batch[128] = L"";

  if (slash) {
    size_t dlen = (size_t)(slash - base_path) + 1;
    if (dlen >= (sizeof(dir) / sizeof(wchar_t))) dlen = (sizeof(dir) / sizeof(wchar_t)) - 1;
    wcsncpy_s(dir, sizeof(dir) / sizeof(wchar_t), base_path, dlen);
  }
  if (file[0] != L'\0') {
    if (dot && dot > file) {
      size_t slen = (size_t)(dot - file);
      if (slen >= (sizeof(stem) / sizeof(wchar_t))) slen = (sizeof(stem) / sizeof(wchar_t)) - 1;
      wcsncpy_s(stem, sizeof(stem) / sizeof(wchar_t), file, slen);
      _snwprintf_s(ext, sizeof(ext) / sizeof(wchar_t), _TRUNCATE, L"%s", dot);
    } else {
      _snwprintf_s(stem, sizeof(stem) / sizeof(wchar_t), _TRUNCATE, L"%s", file);
    }
  }

  sanitize_file_component(batch_code, safe_batch, sizeof(safe_batch) / sizeof(wchar_t));
  _snwprintf_s(out_path, out_count, _TRUNCATE, L"%s%s_%s%s", dir, stem, safe_batch, ext);
}

void batch_certificate_write_csv(BatchCertificateRuntimeState* cert, const wchar_t* report_path)
{
  if (!cert || !report_path) return;
  if (cert->batch_code[0] != L'\0') {
    wchar_t out_path[MAX_PATH] = {0};
    build_report_path_with_batch_code(report_path, cert->batch_code, out_path, sizeof(out_path) / sizeof(wchar_t));
    CreateDirectoryW(L"reports", NULL);
    FILE* f = _wfopen(out_path[0] ? out_path : report_path, L"w");
    if (f) {
      fseek(f, 0, SEEK_END);
      fwprintf(f, L"BatchCode,%s,RecipeCode,%s,OpenDate,%s\n",
               cert->batch_code,
               cert->recipe_code,
               cert->open_date);
      write_measurement_data(f, cert);
      fclose(f);
    }
  }
}

static int parse_indexed_key(const wchar_t* key,
                             const wchar_t* prefix,
                             const wchar_t* suffix,
                             int* out_index)
{
  const wchar_t* p = NULL;
  int idx = 0;
  if (!key || !prefix || !suffix || !out_index) return 0;
  if (wcsncmp(key, prefix, wcslen(prefix)) != 0) return 0;
  p = key + wcslen(prefix);
  if (!iswdigit(*p)) return 0;
  while (iswdigit(*p)) {
    idx = (idx * 10) + (*p - L'0');
    p++;
  }
  if (wcscmp(p, suffix) != 0) return 0;
  if (idx < 1 || idx > MAX_MEASUREMENTS) return 0;
  *out_index = idx - 1;
  return 1;
}

int batch_certificate_parse_state_line(BatchCertificateRuntimeState* cert, const wchar_t* key, const wchar_t* val)
{
  int idx = -1;
  if (!cert || !key || !val) return 0;
  if (_wcsicmp(key, L"batch_code") == 0) {
    _snwprintf_s(cert->batch_code, sizeof(cert->batch_code) / sizeof(wchar_t), _TRUNCATE, L"%s", val);
    return 1;
  }
  if (_wcsicmp(key, L"recipe_code") == 0) {
    _snwprintf_s(cert->recipe_code, sizeof(cert->recipe_code) / sizeof(wchar_t), _TRUNCATE, L"%s", val);
    return 1;
  }
  if (_wcsicmp(key, L"batch_open_date") == 0) {
    _snwprintf_s(cert->open_date, sizeof(cert->open_date) / sizeof(wchar_t), _TRUNCATE, L"%s", val);
    return 1;
  }
  if (_wcsicmp(key, L"batch_certificate_suspended") == 0) {
    cert->suspended = (wcstol(val, NULL, 10) != 0) ? 1 : 0;
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_name", &idx)) {
    _snwprintf_s(cert->meas[idx].name, sizeof(cert->meas[idx].name) / sizeof(wchar_t), _TRUNCATE, L"%s", val);
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_samples", &idx)) {
    cert->meas[idx].samples = _wcstoui64(val, NULL, 10);
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_pass", &idx)) {
    cert->meas[idx].pass = _wcstoui64(val, NULL, 10);
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_fail", &idx)) {
    cert->meas[idx].fail = _wcstoui64(val, NULL, 10);
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_sum", &idx)) {
    cert->meas[idx].sum = wcstod(val, NULL);
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_min", &idx)) {
    cert->meas[idx].min = wcstod(val, NULL);
    return 1;
  }
  if (parse_indexed_key(key, L"measurement", L"_max", &idx)) {
    cert->meas[idx].max = wcstod(val, NULL);
    return 1;
  }
  return 0;
}

void batch_certificate_write_state(FILE* f, const BatchCertificateRuntimeState* cert)
{
  if (!f || !cert) return;
  fwprintf(f, L"batch_code: %s\n", cert->batch_code);
  fwprintf(f, L"recipe_code: %s\n", cert->recipe_code);
  fwprintf(f, L"batch_open_date: %s\n", cert->open_date);
  fwprintf(f, L"batch_certificate_suspended: %d\n", cert->suspended ? 1 : 0);
  for (int i = 0; i < MAX_MEASUREMENTS; ++i) {
    const BatchCertificateMeasurementRecord* r = &cert->meas[i];
    if (r->name[0] == L'\0') continue;
    fwprintf(f, L"measurement%d_name: %s\n", i + 1, r->name);
    fwprintf(f, L"measurement%d_samples: %llu\n", i + 1, (unsigned long long)r->samples);
    fwprintf(f, L"measurement%d_pass: %llu\n", i + 1, (unsigned long long)r->pass);
    fwprintf(f, L"measurement%d_fail: %llu\n", i + 1, (unsigned long long)r->fail);
    fwprintf(f, L"measurement%d_sum: %.17g\n", i + 1, r->sum);
    fwprintf(f, L"measurement%d_min: %.17g\n", i + 1, r->min);
    fwprintf(f, L"measurement%d_max: %.17g\n", i + 1, r->max);
  }
}

static void trim_line(wchar_t* s)
{
  wchar_t* start = s;
  wchar_t* end;
  while (*start && iswspace(*start)) start++;
  if (*start == L'\0') {
    *s = L'\0';
    return;
  }
  end = start + wcslen(start) - 1;
  while (end > start && iswspace(*end)) end--;
  end[1] = L'\0';
  if (start != s) memmove(s, start, (wcslen(start) + 1) * sizeof(wchar_t));
}

void batch_certificate_open(AppState* app, const wchar_t* batch_code, const wchar_t* recipe_name)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  batch_certificate_reset(&app->batch_certificate);
  batch_certificate_on_open(&app->batch_certificate, batch_code, recipe_name);
  app->batch_certificate.suspended = 0;
  LeaveCriticalSection(&app->status_lock);
}

void batch_certificate_resume(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  app->batch_certificate.suspended = 0;
  LeaveCriticalSection(&app->status_lock);
  batch_certificate_save(app, BATCH_CERTIFICATE_FILE_NAME);
}

void batch_certificate_suspend(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  app->batch_certificate.suspended = 1;
  LeaveCriticalSection(&app->status_lock);
  batch_certificate_save(app, BATCH_CERTIFICATE_FILE_NAME);
}

void batch_certificate_close(AppState* app, const wchar_t* report_path)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  batch_certificate_write_csv(&app->batch_certificate, report_path);
  LeaveCriticalSection(&app->status_lock);
}

void batch_certificate_write(AppState* app, const wchar_t* report_path)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  batch_certificate_write_csv(&app->batch_certificate, report_path);
  LeaveCriticalSection(&app->status_lock);
}

int batch_certificate_load(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  FILE* f = _wfopen(path, L"r");
  if (!f) return 0;

  BatchCertificateRuntimeState cert = {0};
  init_measurement_records_from_recipe(&cert);
  wchar_t line[256];
  while (fgetws(line, (int)(sizeof(line) / sizeof(wchar_t)), f)) {
    wchar_t* hash = wcschr(line, L'#');
    if (hash) *hash = L'\0';
    trim_line(line);
    if (line[0] == L'\0') continue;
    wchar_t* colon = wcschr(line, L':');
    if (!colon) continue;
    *colon = L'\0';
    wchar_t* key = line;
    wchar_t* val = colon + 1;
    trim_line(key);
    trim_line(val);
    batch_certificate_parse_state_line(&cert, key, val);
  }
  fclose(f);

  EnterCriticalSection(&app->status_lock);
  app->batch_certificate = cert;
  LeaveCriticalSection(&app->status_lock);
  return 1;
}

int batch_certificate_save(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  BatchCertificateRuntimeState cert = {0};
  EnterCriticalSection(&app->status_lock);
  cert = app->batch_certificate;
  LeaveCriticalSection(&app->status_lock);

  FILE* f = _wfopen(path, L"w");
  if (!f) return 0;
  fwprintf(f, L"# Batch certificate state (auto-saved)\n");
  batch_certificate_write_state(f, &cert);
  fclose(f);
  return 1;
}

void batch_certificate_on_cycle_result(AppState* app)
{
  if (!app) return;
  if (!app->batch.open || app->batch.suspended) return;

  int sup_count = clamp_int(g_cfg.config.num_supervisors, 0, MAX_SUPERVISORS);

  EnterCriticalSection(&app->status_lock);
  if (app->batch_certificate.suspended) {
    LeaveCriticalSection(&app->status_lock);
    return;
  }
  for (int ctx = 0; ctx < sup_count; ++ctx) {
    int mcount = clamp_int(g_cfg.recipe.supervisors[ctx].num_meas, 0, MAX_MEASUREMENTS);
    if (!app->sup_rt[ctx].has_result) continue;

    for (int m = 0; m < mcount; ++m) {
      int def_idx = g_cfg.recipe.supervisors[ctx].meas[m].idx;
      MeasurementRuntimeState* rt = &app->sup_rt[ctx].meas[m];
      if (def_idx < 0 || def_idx >= MAX_MEASUREMENTS) continue;
      if (app->batch_certificate.meas[def_idx].name[0] == L'\0') continue;

      BatchCertificateMeasurementRecord* rec = &app->batch_certificate.meas[def_idx];
      double v = rt->result.output;
      rec->samples += 1;
      rec->sum += v;
      if (rec->samples == 1) {
        rec->min = v;
        rec->max = v;
      } else {
        if (v < rec->min) rec->min = v;
        if (v > rec->max) rec->max = v;
      }
      if (rt->result.pass == MEAS_RESULT_PASS) rec->pass += 1;
      else rec->fail += 1;
    }
  }
  LeaveCriticalSection(&app->status_lock);
}



