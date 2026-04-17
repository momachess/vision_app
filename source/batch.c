#include "batch.h"
#include "app.h"
#include "config.h"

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

static int write_batch_file(const wchar_t* path, int batch_open, int batch_suspended,
                            uint64_t batch_cycles, uint64_t batch_pass, uint64_t batch_fail,
                            const uint64_t* batch_ctx_pass, const uint64_t* batch_ctx_fail,
                            const wchar_t* batch_code)
{
  FILE* f = _wfopen(path, L"w");
  if (!f) return 0;
  fwprintf(f, L"# Batch state (auto-saved)\n");
  fwprintf(f, L"batch_open: %d\n", batch_open ? 1 : 0);
  fwprintf(f, L"batch_suspended: %d\n", batch_suspended ? 1 : 0);
  fwprintf(f, L"batch_cycles: %llu\n", (unsigned long long)batch_cycles);
  fwprintf(f, L"batch_pass: %llu\n", (unsigned long long)batch_pass);
  fwprintf(f, L"batch_fail: %llu\n", (unsigned long long)batch_fail);
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    uint64_t p = batch_ctx_pass ? batch_ctx_pass[c] : 0;
    uint64_t fl = batch_ctx_fail ? batch_ctx_fail[c] : 0;
    fwprintf(f, L"batch_ctx%d_pass: %llu\n", c + 1, (unsigned long long)p);
    fwprintf(f, L"batch_ctx%d_fail: %llu\n", c + 1, (unsigned long long)fl);
  }
  fwprintf(f, L"batch_code: %s\n", batch_code ? batch_code : L"");
  fclose(f);
  return 1;
}

static void make_batch_code(wchar_t* out, size_t out_count)
{
  SYSTEMTIME st;
  if (!out || out_count == 0) return;
  GetLocalTime(&st);
  wcscpy_s(out, out_count, L"B0123456789");
}

void batch_open(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  app->batch.open = 1;
  app->batch.suspended = 0;
  app->batch.cycles = 0;
  app->batch.pass = 0;
  app->batch.fail = 0;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    app->batch.ctx_pass[c] = 0;
    app->batch.ctx_fail[c] = 0;
  }
  make_batch_code(app->batch.code, sizeof(app->batch.code) / sizeof(wchar_t));
  LeaveCriticalSection(&app->status_lock);
  batch_save(app, BATCH_FILE_NAME);
}

void batch_resume(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->batch.open) app->batch.suspended = 0;
  LeaveCriticalSection(&app->status_lock);
  batch_save(app, BATCH_FILE_NAME);
}

void batch_suspend(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->batch.open) app->batch.suspended = 1;
  LeaveCriticalSection(&app->status_lock);
  batch_save(app, BATCH_FILE_NAME);
}

void batch_close(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  app->batch.open = 0;
  app->batch.suspended = 0;
  app->batch.cycles = 0;
  app->batch.pass = 0;
  app->batch.fail = 0;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    app->batch.ctx_pass[c] = 0;
    app->batch.ctx_fail[c] = 0;
  }
  app->batch.code[0] = L'\0';
  LeaveCriticalSection(&app->status_lock);
  batch_save(app, BATCH_FILE_NAME);
}

void batch_on_cycle_result(AppState* app,
                           const int* ctx_pass,
                           const int* ctx_has_result,
                           int ctx_count,
                           uint64_t grouped_pass_count,
                           uint64_t grouped_fail_count)
{
  if (!app) return;
  if (ctx_count < 0) ctx_count = 0;
  if (ctx_count > MAX_SUPERVISORS) ctx_count = MAX_SUPERVISORS;

  EnterCriticalSection(&app->status_lock);
  if (app->batch.open && !app->batch.suspended) {
    app->batch.cycles += 1;
    app->batch.pass += grouped_pass_count;
    app->batch.fail += grouped_fail_count;
    for (int i = 0; i < ctx_count; ++i) {
      if (ctx_has_result && !ctx_has_result[i]) continue;
      if (ctx_pass && ctx_pass[i]) app->batch.ctx_pass[i] += 1;
      else app->batch.ctx_fail[i] += 1;
    }
  }
  LeaveCriticalSection(&app->status_lock);
}

int batch_load(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  FILE* f = _wfopen(path, L"r");
  if (!f) return 0;

  int open = 0;
  int suspended = 0;
  uint64_t bcycles = 0, bpass = 0, bfail = 0;
  uint64_t ctx_pass[MAX_SUPERVISORS] = {0};
  uint64_t ctx_fail[MAX_SUPERVISORS] = {0};
  wchar_t bcode[64] = {0};

  wchar_t line[256];
  while (fgetws(line, (int)(sizeof(line) / sizeof(wchar_t)), f)) {
    wchar_t* hash = wcschr(line, L'#');
    if (hash) *hash = '\0';
    trim_line(line);
    if (line[0] == L'\0') continue;

    wchar_t* colon = wcschr(line, L':');
    if (!colon) continue;
    *colon = '\0';
    wchar_t* key = line;
    wchar_t* val = colon + 1;
    trim_line(key);
    trim_line(val);

    if (_wcsicmp(key, L"batch_open") == 0) open = (wcstol(val, NULL, 10) != 0);
    else if (_wcsicmp(key, L"batch_suspended") == 0) suspended = (wcstol(val, NULL, 10) != 0);
    else if (_wcsicmp(key, L"batch_cycles") == 0) bcycles = _wcstoui64(val, NULL, 10);
    else if (_wcsicmp(key, L"batch_pass") == 0) bpass = _wcstoui64(val, NULL, 10);
    else if (_wcsicmp(key, L"batch_fail") == 0) bfail = _wcstoui64(val, NULL, 10);
    else {
      int idx = 0;
      if (swscanf_s(key, L"batch_ctx%d_pass", &idx) == 1 && idx >= 1 && idx <= MAX_SUPERVISORS) {
        ctx_pass[idx - 1] = _wcstoui64(val, NULL, 10);
      } else if (swscanf_s(key, L"batch_ctx%d_fail", &idx) == 1 && idx >= 1 && idx <= MAX_SUPERVISORS) {
        ctx_fail[idx - 1] = _wcstoui64(val, NULL, 10);
      } else if (_wcsicmp(key, L"batch_code") == 0) {
        _snwprintf_s(bcode, sizeof(bcode) / sizeof(wchar_t), _TRUNCATE, L"%s", val);
      }
    }
  }

  fclose(f);
  EnterCriticalSection(&app->status_lock);
  app->batch.open = open ? 1 : 0;
  app->batch.suspended = suspended ? 1 : 0;
  app->batch.cycles = bcycles;
  app->batch.pass = bpass;
  app->batch.fail = bfail;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    app->batch.ctx_pass[c] = ctx_pass[c];
    app->batch.ctx_fail[c] = ctx_fail[c];
  }
  _snwprintf_s(app->batch.code, sizeof(app->batch.code) / sizeof(wchar_t), _TRUNCATE, L"%s", bcode);
  LeaveCriticalSection(&app->status_lock);
  return 1;
}

int batch_save(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  int open = 0;
  int suspended = 0;
  uint64_t bcycles = 0, bpass = 0, bfail = 0;
  uint64_t ctx_pass[MAX_SUPERVISORS] = {0};
  uint64_t ctx_fail[MAX_SUPERVISORS] = {0};
  wchar_t bcode[64] = {0};
  EnterCriticalSection(&app->status_lock);
  open = app->batch.open;
  suspended = app->batch.suspended;
  bcycles = app->batch.cycles;
  bpass = app->batch.pass;
  bfail = app->batch.fail;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    ctx_pass[c] = app->batch.ctx_pass[c];
    ctx_fail[c] = app->batch.ctx_fail[c];
  }
  _snwprintf_s(bcode, sizeof(bcode) / sizeof(wchar_t), _TRUNCATE, L"%s", app->batch.code);
  LeaveCriticalSection(&app->status_lock);
  return write_batch_file(path, open, suspended, bcycles, bpass, bfail, ctx_pass, ctx_fail, bcode);
}
