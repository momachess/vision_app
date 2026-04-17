#include "shift_report.h"
#include "app.h"
#include "config.h"

void shift_report_reset(ShiftSimpleReportState* rep)
{
  if (!rep) return;
  memset(rep, 0, sizeof(*rep));
}

void shift_report_on_cycle(ShiftSimpleReportState* rep, const int* ctx_pass, const int* ctx_has_result, int ctx_count)
{
  if (!rep) return;
  if (ctx_count < 0) ctx_count = 0;
  if (ctx_count > MAX_SUPERVISORS) ctx_count = MAX_SUPERVISORS;
  for (int c = 0; c < ctx_count; ++c) {
    if (ctx_has_result && !ctx_has_result[c]) continue;
    rep->ctx_cycles[c] += 1;
    if (ctx_pass && ctx_pass[c]) rep->ctx_pass[c] += 1;
    else rep->ctx_fail[c] += 1;
  }
}

int shift_report_parse_key_value(ShiftSimpleReportState* rep, const wchar_t* key, const wchar_t* val)
{
  if (!rep || !key || !val) return 0;
  int idx = 0;
  if (swscanf_s(key, L"shift_ctx%d_cycles", &idx) == 1 && idx >= 1 && idx <= MAX_SUPERVISORS) {
    rep->ctx_cycles[idx - 1] = _wcstoui64(val, NULL, 10);
    return 1;
  }
  if (swscanf_s(key, L"shift_ctx%d_pass", &idx) == 1 && idx >= 1 && idx <= MAX_SUPERVISORS) {
    rep->ctx_pass[idx - 1] = _wcstoui64(val, NULL, 10);
    return 1;
  }
  if (swscanf_s(key, L"shift_ctx%d_fail", &idx) == 1 && idx >= 1 && idx <= MAX_SUPERVISORS) {
    rep->ctx_fail[idx - 1] = _wcstoui64(val, NULL, 10);
    return 1;
  }
  return 0;
}

void shift_report_write_yaml(FILE* f, const ShiftSimpleReportState* rep)
{
  if (!f || !rep) return;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    fwprintf(f, L"shift_ctx%d_cycles: %llu\n", c + 1, (unsigned long long)rep->ctx_cycles[c]);
    fwprintf(f, L"shift_ctx%d_pass: %llu\n", c + 1, (unsigned long long)rep->ctx_pass[c]);
    fwprintf(f, L"shift_ctx%d_fail: %llu\n", c + 1, (unsigned long long)rep->ctx_fail[c]);
  }
}

void shift_report_write_csv_header(FILE* f)
{
  if (!f) return;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    fwprintf(f, L",ctx%d_cycles,ctx%d_pass,ctx%d_fail", c + 1, c + 1, c + 1);
  }
}

void shift_report_write_csv_row(FILE* f, const ShiftSimpleReportState* rep)
{
  if (!f || !rep) return;
  for (int c = 0; c < MAX_SUPERVISORS; ++c) {
    fwprintf(f, L",%llu,%llu,%llu",
             (unsigned long long)rep->ctx_cycles[c],
             (unsigned long long)rep->ctx_pass[c],
             (unsigned long long)rep->ctx_fail[c]);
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

static int write_report_file(const wchar_t* path, int shift_current, const ShiftSimpleReportState* report)
{
  FILE* f = _wfopen(path, L"w");
  if (!f) return 0;
  fwprintf(f, L"# Shift simple report state (auto-saved)\n");
  fwprintf(f, L"shift_report_current: %d\n", shift_current);
  fwprintf(f, L"shift_report_suspended: %d\n", report->suspended ? 1 : 0);
  shift_report_write_yaml(f, report);
  fclose(f);
  return 1;
}

static void append_report_history(const wchar_t* path, int shift_idx, const ShiftSimpleReportState* report)
{
  CreateDirectoryW(L"reports", NULL);
  FILE* f = _wfopen(path, L"a+");
  if (!f) return;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  if (size == 0) {
    fwprintf(f, L"timestamp,shift");
    shift_report_write_csv_header(f);
    fwprintf(f, L"\n");
  }
  SYSTEMTIME st;
  GetLocalTime(&st);
  fwprintf(f, L"%04u-%02u-%02u %02u:%02u:%02u,%d",
           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, shift_idx);
  shift_report_write_csv_row(f, report);
  fwprintf(f, L"\n");
  fclose(f);
}

int shift_report_load(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  FILE* f = _wfopen(path, L"r");
  if (!f) return 0;

  int current = 0;
  int suspended = 0;
  ShiftSimpleReportState report = {0};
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
    if (_wcsicmp(key, L"shift_report_current") == 0 || _wcsicmp(key, L"shift_current") == 0) current = (int)wcstol(val, NULL, 10);
    else if (_wcsicmp(key, L"shift_report_anchor_ymd") == 0) {
      // Legacy key retained for backward-compatible loads; intentionally ignored.
    }
    else if (_wcsicmp(key, L"shift_report_suspended") == 0) suspended = (wcstol(val, NULL, 10) != 0) ? 1 : 0;
    else shift_report_parse_key_value(&report, key, val);
  }
  fclose(f);

  EnterCriticalSection(&app->status_lock);
  app->shift_report = report;
  app->shift_report.current = current;
  app->shift_report.suspended = suspended;
  LeaveCriticalSection(&app->status_lock);
  return 1;
}

int shift_report_save(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  int current = 0;
  ShiftSimpleReportState report = {0};
  EnterCriticalSection(&app->status_lock);
  current = app->shift_report.current;
  report = app->shift_report;
  LeaveCriticalSection(&app->status_lock);
  return write_report_file(path, current, &report);
}

void shift_report_resume(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->shift_report.current != 0) app->shift_report.suspended = 0;
  LeaveCriticalSection(&app->status_lock);
  shift_report_save(app, SHIFT_REPORT_FILE_NAME);
}

void shift_report_suspend(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->shift_report.current != 0) app->shift_report.suspended = 1;
  LeaveCriticalSection(&app->status_lock);
  shift_report_save(app, SHIFT_REPORT_FILE_NAME);
}

void shift_report_update_current(AppState* app, int shift_current)
{
  if (!app) return;
  int next = shift_current;
  int shift_changed = 0;

  int current = 0;
  ShiftSimpleReportState report = {0};
  EnterCriticalSection(&app->status_lock);
  current = app->shift_report.current;
  shift_changed = app->shift.current_shift_changed;
  report = app->shift_report;
  LeaveCriticalSection(&app->status_lock);

  if (next != 0 && shift_changed) {
    append_report_history(SHIFT_REPORT_HISTORY_FILE, current == 0 ? next : current, &report);
    EnterCriticalSection(&app->status_lock);
    {
      int suspended_state = app->shift_report.suspended;
    app->shift_report.current = next;
    shift_report_reset(&app->shift_report);
    app->shift_report.current = next;
      app->shift_report.suspended = suspended_state;
    }
    LeaveCriticalSection(&app->status_lock);
    shift_report_save(app, SHIFT_REPORT_FILE_NAME);
  } else if (current == 0 && next != 0) {
    EnterCriticalSection(&app->status_lock);
    app->shift_report.current = next;
    LeaveCriticalSection(&app->status_lock);
    shift_report_save(app, SHIFT_REPORT_FILE_NAME);
  }
}

void shift_report_on_cycle_result(AppState* app, const int* ctx_pass, const int* ctx_has_result, int ctx_count)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->shift_report.current != 0 && !app->shift_report.suspended) {
    shift_report_on_cycle(&app->shift_report, ctx_pass, ctx_has_result, ctx_count);
  }
  LeaveCriticalSection(&app->status_lock);
}

void shift_report_on_batch_close(AppState* app)
{
  if (!app) return;
  int current = 0;
  ShiftSimpleReportState report = {0};
  EnterCriticalSection(&app->status_lock);
  current = app->shift_report.current;
  report = app->shift_report;
  shift_report_reset(&app->shift_report);
  app->shift_report.current = 0;
  app->shift_report.suspended = 0;
  LeaveCriticalSection(&app->status_lock);
  if (current != 0) append_report_history(SHIFT_REPORT_HISTORY_FILE, current, &report);
  shift_report_save(app, SHIFT_REPORT_FILE_NAME);
}
