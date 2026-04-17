#include "shift.h"
#include "app.h"
#include "config.h"

void shift_reset(ShiftRuntimeState* shift)
{
  if (!shift) return;
  memset(shift, 0, sizeof(*shift));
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

static int write_shift_file(const wchar_t* path, int shift_current, int shift_suspended,
                            int shift_anchor_ymd, uint64_t cycles, uint64_t pass, uint64_t fail)
{
  FILE* f = _wfopen(path, L"w");
  if (!f) return 0;
  fwprintf(f, L"# Shift state (auto-saved)\n");
  fwprintf(f, L"shift_current: %d\n", shift_current);
  fwprintf(f, L"shift_anchor_ymd: %d\n", shift_anchor_ymd);
  fwprintf(f, L"shift_suspended: %d\n", shift_suspended ? 1 : 0);
  fwprintf(f, L"shift_cycles: %llu\n", (unsigned long long)cycles);
  fwprintf(f, L"shift_pass: %llu\n", (unsigned long long)pass);
  fwprintf(f, L"shift_fail: %llu\n", (unsigned long long)fail);
  fclose(f);
  return 1;
}

static void append_shift_history(const wchar_t* path, int shift_idx, uint64_t cycles, uint64_t pass, uint64_t fail)
{
  CreateDirectoryW(L"reports", NULL);
  FILE* f = _wfopen(path, L"a+");
  if (!f) return;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  if (size == 0) fwprintf(f, L"timestamp,shift,cycles,pass,fail\n");

  SYSTEMTIME st;
  GetLocalTime(&st);
  fwprintf(f, L"%04u-%02u-%02u %02u:%02u:%02u,%d,%llu,%llu,%llu\n",
           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
           shift_idx, (unsigned long long)cycles, (unsigned long long)pass, (unsigned long long)fail);
  fclose(f);
}

static int current_day_ymd(const SYSTEMTIME* st)
{
  if (!st) return 0;
  return (int)st->wYear * 10000 + (int)st->wMonth * 100 + (int)st->wDay;
}

static int previous_day_ymd(const SYSTEMTIME* st)
{
  if (!st) return 0;
  SYSTEMTIME midnight = *st;
  FILETIME ft = {0};
  ULARGE_INTEGER ui = {0};
  const ULONGLONG one_day_100ns = 24ULL * 60ULL * 60ULL * 10000000ULL;
  midnight.wHour = 0;
  midnight.wMinute = 0;
  midnight.wSecond = 0;
  midnight.wMilliseconds = 0;
  if (!SystemTimeToFileTime(&midnight, &ft)) return current_day_ymd(st);
  ui.LowPart = ft.dwLowDateTime;
  ui.HighPart = ft.dwHighDateTime;
  if (ui.QuadPart < one_day_100ns) return current_day_ymd(st);
  ui.QuadPart -= one_day_100ns;
  ft.dwLowDateTime = ui.LowPart;
  ft.dwHighDateTime = ui.HighPart;
  if (!FileTimeToSystemTime(&ft, &midnight)) return current_day_ymd(st);
  return current_day_ymd(&midnight);
}

static int compute_current_shift(const AppConfig* cfg, int hour, int minute, const SYSTEMTIME* now_st, int* out_anchor_ymd)
{
  // Determine the active configured shift for the given local wall-clock time.
  //
  // Selection rule:
  // - Among enabled shifts, pick the one with the latest start time that is <= now.
  //   Example (06:00, 14:00, 22:00): at 15:30 we pick 14:00.
  //
  // Midnight rollover rule:
  // - If no shift start is <= now (e.g., now is 02:00 and first start is 06:00),
  //   we are in the "overnight tail" of the previous operational day. In that case
  //   we select the last enabled shift from configuration order.
  //
  // Anchor day:
  // - out_anchor_ymd identifies the operational day the selected shift occurrence
  //   belongs to (YYYYMMDD). Normal same-day matches use today's date; overnight-tail
  //   matches use previous day. This lets callers detect a new shift occurrence even
  //   when the shift index is unchanged across midnight (e.g., 22:00-06:00).
  int best_idx = -1;
  int best_start = -1;
  int fallback_idx = 0;
  int anchor_ymd = now_st ? current_day_ymd(now_st) : 0;
  // Scan enabled shifts and keep:
  // - best_idx: latest start <= now
  // - fallback_idx: last enabled shift (used only for overnight-tail fallback)
  for (int i = 0; i < MAX_SHIFTS; ++i) {
    if (!cfg->config.shifts[i].enabled) continue;
    fallback_idx = i + 1;
    int start = cfg->config.shifts[i].start_hour;
    int start_min = cfg->config.shifts[i].start_min;
    if (start < 0) start = 0;
    if (start > 23) start = 23;
    if (start_min < 0) start_min = 0;
    if (start_min > 59) start_min = 59;
    int start_total = start * 60 + start_min;
    int now_total = hour * 60 + minute;
    if (start_total <= now_total && start_total >= best_start) {
      best_start = start_total;
      best_idx = i + 1;
    }
  }
  // Normal case: found a same-day shift start <= now.
  if (best_idx != -1) {
    if (out_anchor_ymd) *out_anchor_ymd = anchor_ymd;
    return best_idx;
  }
  // Overnight-tail case: wrap to previous operational day and pick last enabled shift.
  if (fallback_idx != 0) {
    if (out_anchor_ymd) *out_anchor_ymd = now_st ? previous_day_ymd(now_st) : anchor_ymd;
    return fallback_idx;
  }
  // No enabled shifts configured.
  if (out_anchor_ymd) *out_anchor_ymd = 0;
  return 0;
}

int shift_load(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  FILE* f = _wfopen(path, L"r");
  if (!f) return 0;

  int current = 0;
  int anchor_ymd = 0;
  int suspended = 0;
  uint64_t cycles = 0, pass = 0, fail = 0;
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

    if (_wcsicmp(key, L"shift_current") == 0) current = (int)wcstol(val, NULL, 10);
    else if (_wcsicmp(key, L"shift_anchor_ymd") == 0) anchor_ymd = (int)wcstol(val, NULL, 10);
    else if (_wcsicmp(key, L"shift_suspended") == 0) suspended = (wcstol(val, NULL, 10) != 0);
    else if (_wcsicmp(key, L"shift_cycles") == 0) cycles = _wcstoui64(val, NULL, 10);
    else if (_wcsicmp(key, L"shift_pass") == 0) pass = _wcstoui64(val, NULL, 10);
    else if (_wcsicmp(key, L"shift_fail") == 0) fail = _wcstoui64(val, NULL, 10);
  }
  fclose(f);

  EnterCriticalSection(&app->status_lock);
  app->shift.current = current;
  app->shift.anchor_ymd = anchor_ymd;
  app->shift.current_shift_changed = 0;
  app->shift.suspended = suspended ? 1 : 0;
  app->shift.cycles = cycles;
  app->shift.pass = pass;
  app->shift.fail = fail;
  LeaveCriticalSection(&app->status_lock);
  return 1;
}

int shift_save(AppState* app, const wchar_t* path)
{
  if (!app || !path) return 0;
  int current = 0;
  int anchor_ymd = 0;
  int suspended = 0;
  uint64_t cycles = 0, pass = 0, fail = 0;
  EnterCriticalSection(&app->status_lock);
  current = app->shift.current;
  anchor_ymd = app->shift.anchor_ymd;
  suspended = app->shift.suspended;
  cycles = app->shift.cycles;
  pass = app->shift.pass;
  fail = app->shift.fail;
  LeaveCriticalSection(&app->status_lock);
  return write_shift_file(path, current, suspended, anchor_ymd, cycles, pass, fail);
}

void shift_resume(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->shift.current != 0) app->shift.suspended = 0;
  LeaveCriticalSection(&app->status_lock);
  shift_save(app, SHIFT_FILE_NAME);
}

void shift_suspend(AppState* app)
{
  if (!app) return;
  EnterCriticalSection(&app->status_lock);
  if (app->shift.current != 0) app->shift.suspended = 1;
  LeaveCriticalSection(&app->status_lock);
  shift_save(app, SHIFT_FILE_NAME);
}

int shift_update_current(AppState* app)
{
  if (!app) return 0;
  SYSTEMTIME st;
  GetLocalTime(&st);
  int next_anchor_ymd = 0;
  int next = compute_current_shift(&g_cfg, st.wHour, st.wMinute, &st, &next_anchor_ymd);

  int current = 0;
  int current_anchor_ymd = 0;
  int changed = 0;
  uint64_t cycles = 0, pass = 0, fail = 0;
  EnterCriticalSection(&app->status_lock);
  current = app->shift.current;
  current_anchor_ymd = app->shift.anchor_ymd;
  cycles = app->shift.cycles;
  pass = app->shift.pass;
  fail = app->shift.fail;
  LeaveCriticalSection(&app->status_lock);

  if (next != 0 && (next != current || next_anchor_ymd != current_anchor_ymd)) {
    changed = 1;
    append_shift_history(SHIFT_HISTORY_FILE, current == 0 ? next : current, cycles, pass, fail);
    EnterCriticalSection(&app->status_lock);
    app->shift.current = next;
    app->shift.anchor_ymd = next_anchor_ymd;
    app->shift.cycles = 0;
    app->shift.pass = 0;
    app->shift.fail = 0;
    LeaveCriticalSection(&app->status_lock);
    shift_save(app, SHIFT_FILE_NAME);
  } else if (current == 0 && next != 0) {
    changed = 1;
    EnterCriticalSection(&app->status_lock);
    app->shift.current = next;
    app->shift.anchor_ymd = next_anchor_ymd;
    LeaveCriticalSection(&app->status_lock);
    shift_save(app, SHIFT_FILE_NAME);
  } else if (current != 0 && current_anchor_ymd == 0 && next_anchor_ymd != 0) {
    EnterCriticalSection(&app->status_lock);
    app->shift.anchor_ymd = next_anchor_ymd;
    LeaveCriticalSection(&app->status_lock);
    shift_save(app, SHIFT_FILE_NAME);
  }

  EnterCriticalSection(&app->status_lock);
  current = app->shift.current;
  app->shift.current_shift_changed = changed;
  LeaveCriticalSection(&app->status_lock);
  return current;
}

void shift_on_cycle_result(AppState* app,
                           const int* ctx_pass,
                           const int* ctx_has_result,
                           int ctx_count,
                           uint64_t grouped_pass_count,
                           uint64_t grouped_fail_count)
{
  if (!app) return;
  (void)ctx_pass;
  (void)ctx_has_result;
  if (ctx_count < 0) ctx_count = 0;
  if (ctx_count > MAX_SUPERVISORS) ctx_count = MAX_SUPERVISORS;
  EnterCriticalSection(&app->status_lock);
  if (app->shift.current != 0 && !app->shift.suspended) {
    app->shift.cycles += 1;
    app->shift.pass += grouped_pass_count;
    app->shift.fail += grouped_fail_count;
  }
  LeaveCriticalSection(&app->status_lock);
}

void shift_on_batch_close(AppState* app)
{
  if (!app) return;
  int current = 0;
  uint64_t cycles = 0, pass = 0, fail = 0;
  EnterCriticalSection(&app->status_lock);
  current = app->shift.current;
  cycles = app->shift.cycles;
  pass = app->shift.pass;
  fail = app->shift.fail;
  shift_reset(&app->shift);
  LeaveCriticalSection(&app->status_lock);

  if (current != 0) append_shift_history(SHIFT_HISTORY_FILE, current, cycles, pass, fail);
  shift_save(app, SHIFT_FILE_NAME);
}
