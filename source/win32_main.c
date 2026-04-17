#include "app.h"
#include "render.h"
#include "batch.h"
#include "batch_certificate.h"
#include "shift.h"
#include "shift_report.h"
#include "config.h"
#include "supervisor_types.h"

static const wchar_t* kClassName = L"VisionInspectionWnd";
enum {
  IDM_EXIT  = 1003,
  IDM_RECIPE_NEW = 1004,
  IDM_BATCH_OPEN = 1101,
  IDM_BATCH_RESUME = 1102,
  IDM_BATCH_SUSPEND = 1103,
  IDM_BATCH_CLOSE = 1104,
  IDM_BATCH_SINGLE_CYCLE = 1105,
  IDM_BATCH_CALIBRATION = 1106,
  IDM_BATCH_VERIFICATION = 1107,
  IDM_BATCH_TOGGLE_RECORDING = 1108,
  IDM_MODE_INSPECTION = 1151,
  IDM_MODE_EDIT = 1152,
  IDM_VIEW_CHART_TREND = 1201,
  IDM_VIEW_CHART_FRAMES = 1202,
  IDM_VIEW_FRAME_PREV = 1203,
  IDM_VIEW_FRAME_NEXT = 1204,
  IDM_VIEW_CONTEXT_PREV = 1205,
  IDM_VIEW_CONTEXT_NEXT = 1206,
  IDM_VIEW_DISPLAY_PREV = 1207,
  IDM_VIEW_DISPLAY_NEXT = 1208
};

enum {
  IDC_NEW_RECIPE_NAME = 6001,
  IDC_NEW_RECIPE_TYPE = 6002,
  IDC_NEW_RECIPE_OK = 6003,
  IDC_NEW_RECIPE_CANCEL = 6004
};

enum {
  IDC_BATCH_OPEN_CODE = 6101,
  IDC_BATCH_OPEN_RECIPE = 6102,
  IDC_BATCH_OPEN_OK = 6103,
  IDC_BATCH_OPEN_CANCEL = 6104
};

#define MAX_RECIPE_FILES 128

typedef struct NewRecipeDialogState {
  HWND hwnd;
  HWND edit_name;
  HWND combo_type;
  int done;
  int accepted;
  wchar_t recipe_name[64];
  wchar_t supervisor_type_unique_id[64];
} NewRecipeDialogState;

typedef struct BatchOpenDialogState {
  HWND hwnd;
  HWND edit_code;
  HWND combo_recipe;
  int done;
  int accepted;
  wchar_t batch_code[64];
  wchar_t recipe_code[64];
  wchar_t recipe_path[MAX_PATH];
  int recipe_count;
  wchar_t recipe_files[MAX_RECIPE_FILES][MAX_PATH];
  wchar_t recipe_codes[MAX_RECIPE_FILES][64];
} BatchOpenDialogState;

static void sanitize_recipe_file_component(const wchar_t* src, wchar_t* dst, size_t dst_count)
{
  if (!dst || dst_count == 0) return;
  dst[0] = L'\0';
  if (!src) return;

  size_t out = 0;
  int last_was_sep = 0;
  for (size_t i = 0; src[i] != L'\0' && out + 1 < dst_count; ++i) {
    wchar_t c = src[i];
    int invalid = (c < 32) || wcschr(L"\\/:*?\"<>|", c) != NULL;
    if (invalid) c = L'_';
    if (c == L' ' || c == L'\t') c = L'_';
    if (c == L'_') {
      if (last_was_sep) continue;
      last_was_sep = 1;
    } else {
      last_was_sep = 0;
    }
    dst[out++] = c;
  }
  while (out > 0 && (dst[out - 1] == L'_' || dst[out - 1] == L'.')) out--;
  dst[out] = L'\0';
  if (dst[0] == L'\0') {
    _snwprintf_s(dst, dst_count, _TRUNCATE, L"recipe");
  }
}

static void build_recipe_output_path(const wchar_t* recipe_name, wchar_t* out_path, size_t out_count)
{
  wchar_t safe_name[128];
  sanitize_recipe_file_component(recipe_name, safe_name, sizeof(safe_name) / sizeof(wchar_t));
  _snwprintf_s(out_path, out_count, _TRUNCATE, L"recipes\\%s.yaml", safe_name);
}

static int load_recipe_for_open_batch(AppState* app)
{
  if (!app) return 0;
  int batch_open = 0;
  wchar_t recipe_code[64] = {0};
  EnterCriticalSection(&app->status_lock);
  batch_open = app->batch.open;
  _snwprintf_s(recipe_code, sizeof(recipe_code) / sizeof(wchar_t), _TRUNCATE, L"%s", app->batch_certificate.recipe_code);
  LeaveCriticalSection(&app->status_lock);

  if (!batch_open) return 0;
  if (recipe_code[0] == L'\0') return 0;

  wchar_t safe_code[128] = {0};
  wchar_t recipe_path[MAX_PATH] = {0};
  sanitize_recipe_file_component(recipe_code, safe_code, sizeof(safe_code) / sizeof(wchar_t));
  _snwprintf_s(recipe_path, sizeof(recipe_path) / sizeof(wchar_t), _TRUNCATE, L"recipes\\%s.yaml", safe_code);

  recipe_set_defaults(&g_cfg);
  if (recipe_load(recipe_path, &g_cfg)) return 1;
  return 0;
}

static LRESULT CALLBACK new_recipe_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  NewRecipeDialogState* st = (NewRecipeDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  switch (msg) {
  case WM_NCCREATE:
  {
    CREATESTRUCTW* cs = (CREATESTRUCTW*)lparam;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    return TRUE;
  }
  case WM_CREATE:
  {
    st = (NewRecipeDialogState*)((CREATESTRUCTW*)lparam)->lpCreateParams;
    if (!st) return -1;
    CreateWindowW(L"STATIC", L"Recipe Name:",
                  WS_CHILD | WS_VISIBLE,
                  14, 14, 280, 20,
                  hwnd, NULL, NULL, NULL);
    st->edit_name = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                    14, 36, 320, 24,
                                    hwnd, (HMENU)(INT_PTR)IDC_NEW_RECIPE_NAME, NULL, NULL);

    CreateWindowW(L"STATIC", L"Supervisor Type:",
                  WS_CHILD | WS_VISIBLE,
                  14, 70, 280, 20,
                  hwnd, NULL, NULL, NULL);
    st->combo_type = CreateWindowW(L"COMBOBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                   14, 92, 320, 300,
                                   hwnd, (HMENU)(INT_PTR)IDC_NEW_RECIPE_TYPE, NULL, NULL);
    if (st->combo_type) {
      int count = g_supervisor_types.count;
      if (count < 0) count = 0;
      if (count > MAX_SUPERVISOR_TYPES) count = MAX_SUPERVISOR_TYPES;
      for (int i = 0; i < count; ++i) {
        LRESULT idx = SendMessageW(st->combo_type, CB_ADDSTRING, 0, (LPARAM)g_supervisor_types.items[i].name);
        if (idx >= 0) {
          SendMessageW(st->combo_type, CB_SETITEMDATA, (WPARAM)idx, (LPARAM)i);
        }
      }
      SendMessageW(st->combo_type, CB_SETCURSEL, 0, 0);
    }

    CreateWindowW(L"BUTTON", L"OK",
                  WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                  96, 134, 72, 28,
                  hwnd, (HMENU)(INT_PTR)IDC_NEW_RECIPE_OK, NULL, NULL);
    CreateWindowW(L"BUTTON", L"Cancel",
                  WS_CHILD | WS_VISIBLE,
                  186, 134, 72, 28,
                  hwnd, (HMENU)(INT_PTR)IDC_NEW_RECIPE_CANCEL, NULL, NULL);

    if (st->edit_name) SetFocus(st->edit_name);
    return 0;
  }
  case WM_COMMAND:
  {
    int id = LOWORD(wparam);
    if (id == IDC_NEW_RECIPE_OK) {
      if (st && st->edit_name) {
        GetWindowTextW(st->edit_name, st->recipe_name, (int)(sizeof(st->recipe_name) / sizeof(wchar_t)));
      }
      if (!st || st->recipe_name[0] == L'\0') {
        MessageBoxW(hwnd, L"Please insert a recipe name.", L"New Recipe", MB_ICONWARNING | MB_OK);
        return 0;
      }
      LRESULT sel = st && st->combo_type ? SendMessageW(st->combo_type, CB_GETCURSEL, 0, 0) : CB_ERR;
      if (sel == CB_ERR) {
        MessageBoxW(hwnd, L"Please select a supervisor type.", L"New Recipe", MB_ICONWARNING | MB_OK);
        return 0;
      }
      int type_idx = (int)SendMessageW(st->combo_type, CB_GETITEMDATA, (WPARAM)sel, 0);
      if (type_idx < 0 || type_idx >= g_supervisor_types.count) {
        MessageBoxW(hwnd, L"Invalid supervisor type selection.", L"New Recipe", MB_ICONWARNING | MB_OK);
        return 0;
      }
      _snwprintf_s(st->supervisor_type_unique_id,
                   sizeof(st->supervisor_type_unique_id) / sizeof(wchar_t),
                   _TRUNCATE, L"%s", g_supervisor_types.items[type_idx].unique_id);
      st->accepted = 1;
      st->done = 1;
      DestroyWindow(hwnd);
      return 0;
    }
    if (id == IDC_NEW_RECIPE_CANCEL) {
      if (st) {
        st->accepted = 0;
        st->done = 1;
      }
      DestroyWindow(hwnd);
      return 0;
    }
    break;
  }
  case WM_CLOSE:
    if (st) {
      st->accepted = 0;
      st->done = 1;
    }
    DestroyWindow(hwnd);
    return 0;
  case WM_DESTROY:
    if (st) st->done = 1;
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static int prompt_new_recipe_inputs(HWND owner, wchar_t* out_recipe_name, size_t out_recipe_name_count,
                                    wchar_t* out_supervisor_type_unique_id, size_t out_supervisor_type_unique_id_count)
{
  if (!out_recipe_name || out_recipe_name_count == 0 || !out_supervisor_type_unique_id || out_supervisor_type_unique_id_count == 0) return 0;
  out_recipe_name[0] = L'\0';
  out_supervisor_type_unique_id[0] = L'\0';

  static int class_registered = 0;
  if (!class_registered) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = new_recipe_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VisionNewRecipeDlg";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      return 0;
    }
    class_registered = 1;
  }

  NewRecipeDialogState st = {0};
  int w = 360;
  int h = 220;
  int x = CW_USEDEFAULT;
  int y = CW_USEDEFAULT;
  if (owner) {
    RECT rc = {0};
    GetWindowRect(owner, &rc);
    x = rc.left + ((rc.right - rc.left) - w) / 2;
    y = rc.top + ((rc.bottom - rc.top) - h) / 2;
  }

  HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME,
                             L"VisionNewRecipeDlg",
                             L"Create New Recipe",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU,
                             x, y, w, h,
                             owner, NULL, GetModuleHandleW(NULL), &st);
  if (!dlg) return 0;

  st.hwnd = dlg;
  if (owner) EnableWindow(owner, FALSE);
  ShowWindow(dlg, SW_SHOW);
  UpdateWindow(dlg);

  MSG msg;
  while (!st.done && GetMessageW(&msg, NULL, 0, 0) > 0) {
    if (!IsDialogMessageW(dlg, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  if (owner) {
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
  }

  if (!st.accepted) return 0;
  _snwprintf_s(out_recipe_name, out_recipe_name_count, _TRUNCATE, L"%s", st.recipe_name);
  _snwprintf_s(out_supervisor_type_unique_id, out_supervisor_type_unique_id_count, _TRUNCATE, L"%s", st.supervisor_type_unique_id);
  return 1;
}

static int has_yaml_extension(const wchar_t* name)
{
  if (!name) return 0;
  const wchar_t* dot = wcsrchr(name, L'.');
  if (!dot) return 0;
  return (_wcsicmp(dot, L".yaml") == 0) ? 1 : 0;
}

static void recipe_code_from_file_name(const wchar_t* file_name, wchar_t* out_code, size_t out_count)
{
  if (!out_code || out_count == 0) return;
  out_code[0] = L'\0';
  if (!file_name) return;
  _snwprintf_s(out_code, out_count, _TRUNCATE, L"%s", file_name);
  wchar_t* dot = wcsrchr(out_code, L'.');
  if (dot) *dot = L'\0';
}

static int load_recipe_file_list(BatchOpenDialogState* st)
{
  if (!st) return 0;
  st->recipe_count = 0;
  WIN32_FIND_DATAW ffd;
  HANDLE hfind = FindFirstFileW(L"recipes\\*.*", &ffd);
  if (hfind == INVALID_HANDLE_VALUE) return 0;
  do {
    if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
    if (!has_yaml_extension(ffd.cFileName)) continue;
    int idx = st->recipe_count;
    if (idx >= MAX_RECIPE_FILES) break;
    _snwprintf_s(st->recipe_files[idx], sizeof(st->recipe_files[idx]) / sizeof(wchar_t), _TRUNCATE,
                 L"recipes\\%s", ffd.cFileName);
    recipe_code_from_file_name(ffd.cFileName, st->recipe_codes[idx], sizeof(st->recipe_codes[idx]) / sizeof(wchar_t));
    st->recipe_count++;
  } while (FindNextFileW(hfind, &ffd));
  FindClose(hfind);
  return st->recipe_count;
}

static LRESULT CALLBACK batch_open_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  BatchOpenDialogState* st = (BatchOpenDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  switch (msg) {
  case WM_NCCREATE:
  {
    CREATESTRUCTW* cs = (CREATESTRUCTW*)lparam;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    return TRUE;
  }
  case WM_CREATE:
  {
    st = (BatchOpenDialogState*)((CREATESTRUCTW*)lparam)->lpCreateParams;
    if (!st) return -1;
    CreateWindowW(L"STATIC", L"Batch Code:",
                  WS_CHILD | WS_VISIBLE,
                  14, 14, 280, 20,
                  hwnd, NULL, NULL, NULL);
    st->edit_code = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                    14, 36, 320, 24,
                                    hwnd, (HMENU)(INT_PTR)IDC_BATCH_OPEN_CODE, NULL, NULL);
    CreateWindowW(L"STATIC", L"Recipe Code:",
                  WS_CHILD | WS_VISIBLE,
                  14, 70, 280, 20,
                  hwnd, NULL, NULL, NULL);
    st->combo_recipe = CreateWindowW(L"COMBOBOX", L"",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                     14, 92, 320, 240,
                                     hwnd, (HMENU)(INT_PTR)IDC_BATCH_OPEN_RECIPE, NULL, NULL);
    if (st->combo_recipe) {
      for (int i = 0; i < st->recipe_count; ++i) {
        LRESULT idx = SendMessageW(st->combo_recipe, CB_ADDSTRING, 0, (LPARAM)st->recipe_codes[i]);
        if (idx >= 0) SendMessageW(st->combo_recipe, CB_SETITEMDATA, (WPARAM)idx, (LPARAM)i);
      }
      if (st->recipe_count > 0) SendMessageW(st->combo_recipe, CB_SETCURSEL, 0, 0);
    }
    CreateWindowW(L"BUTTON", L"OK",
                  WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                  96, 134, 72, 28,
                  hwnd, (HMENU)(INT_PTR)IDC_BATCH_OPEN_OK, NULL, NULL);
    CreateWindowW(L"BUTTON", L"Cancel",
                  WS_CHILD | WS_VISIBLE,
                  186, 134, 72, 28,
                  hwnd, (HMENU)(INT_PTR)IDC_BATCH_OPEN_CANCEL, NULL, NULL);
    if (st->edit_code) SetFocus(st->edit_code);
    return 0;
  }
  case WM_COMMAND:
  {
    int id = LOWORD(wparam);
    if (id == IDC_BATCH_OPEN_OK) {
      if (st && st->edit_code) {
        GetWindowTextW(st->edit_code, st->batch_code, (int)(sizeof(st->batch_code) / sizeof(wchar_t)));
      }
      if (!st || st->batch_code[0] == L'\0') {
        MessageBoxW(hwnd, L"Please insert a batch code.", L"Open Batch", MB_ICONWARNING | MB_OK);
        return 0;
      }
      LRESULT sel = st && st->combo_recipe ? SendMessageW(st->combo_recipe, CB_GETCURSEL, 0, 0) : CB_ERR;
      if (sel == CB_ERR) {
        MessageBoxW(hwnd, L"Please select a recipe code.", L"Open Batch", MB_ICONWARNING | MB_OK);
        return 0;
      }
      int recipe_idx = (int)SendMessageW(st->combo_recipe, CB_GETITEMDATA, (WPARAM)sel, 0);
      if (recipe_idx < 0 || recipe_idx >= st->recipe_count) {
        MessageBoxW(hwnd, L"Invalid recipe selection.", L"Open Batch", MB_ICONWARNING | MB_OK);
        return 0;
      }
      _snwprintf_s(st->recipe_code, sizeof(st->recipe_code) / sizeof(wchar_t), _TRUNCATE, L"%s", st->recipe_codes[recipe_idx]);
      _snwprintf_s(st->recipe_path, sizeof(st->recipe_path) / sizeof(wchar_t), _TRUNCATE, L"%s", st->recipe_files[recipe_idx]);
      st->accepted = 1;
      st->done = 1;
      DestroyWindow(hwnd);
      return 0;
    }
    if (id == IDC_BATCH_OPEN_CANCEL) {
      if (st) {
        st->accepted = 0;
        st->done = 1;
      }
      DestroyWindow(hwnd);
      return 0;
    }
    break;
  }
  case WM_CLOSE:
    if (st) {
      st->accepted = 0;
      st->done = 1;
    }
    DestroyWindow(hwnd);
    return 0;
  case WM_DESTROY:
    if (st) st->done = 1;
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static int prompt_batch_open_inputs(HWND owner,
                                    wchar_t* out_batch_code, size_t out_batch_code_count,
                                    wchar_t* out_recipe_code, size_t out_recipe_code_count,
                                    wchar_t* out_recipe_path, size_t out_recipe_path_count)
{
  if (!out_batch_code || out_batch_code_count == 0 ||
      !out_recipe_code || out_recipe_code_count == 0 ||
      !out_recipe_path || out_recipe_path_count == 0) return 0;
  out_batch_code[0] = L'\0';
  out_recipe_code[0] = L'\0';
  out_recipe_path[0] = L'\0';

  BatchOpenDialogState st = {0};
  if (load_recipe_file_list(&st) <= 0) {
    MessageBoxW(owner, L"No recipes found in subfolder 'recipes'.", L"Open Batch", MB_ICONWARNING | MB_OK);
    return 0;
  }

  static int class_registered = 0;
  if (!class_registered) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = batch_open_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VisionBatchOpenDlg";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      return 0;
    }
    class_registered = 1;
  }

  int w = 360;
  int h = 220;
  int x = CW_USEDEFAULT;
  int y = CW_USEDEFAULT;
  if (owner) {
    RECT rc = {0};
    GetWindowRect(owner, &rc);
    x = rc.left + ((rc.right - rc.left) - w) / 2;
    y = rc.top + ((rc.bottom - rc.top) - h) / 2;
  }

  HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME,
                             L"VisionBatchOpenDlg",
                             L"Open Batch",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU,
                             x, y, w, h,
                             owner, NULL, GetModuleHandleW(NULL), &st);
  if (!dlg) return 0;

  st.hwnd = dlg;
  if (owner) EnableWindow(owner, FALSE);
  ShowWindow(dlg, SW_SHOW);
  UpdateWindow(dlg);

  MSG msg;
  while (!st.done && GetMessageW(&msg, NULL, 0, 0) > 0) {
    if (!IsDialogMessageW(dlg, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  if (owner) {
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
  }

  if (!st.accepted) return 0;
  _snwprintf_s(out_batch_code, out_batch_code_count, _TRUNCATE, L"%s", st.batch_code);
  _snwprintf_s(out_recipe_code, out_recipe_code_count, _TRUNCATE, L"%s", st.recipe_code);
  _snwprintf_s(out_recipe_path, out_recipe_path_count, _TRUNCATE, L"%s", st.recipe_path);
  return 1;
}

static int get_frames_for_camera_config(AppState* app, int cam_idx)
{
  int frames = 1;
  if (cam_idx >= 0 && cam_idx < MAX_CAMERAS) {
    if (app && cam_idx < app->camera_count && app->cam_cfgs[cam_idx].frames_per_image > 0) {
      frames = (int)app->cam_cfgs[cam_idx].frames_per_image;
    } else if (g_cfg.config.cameras[cam_idx].frames_per_image > 0) {
      frames = (int)g_cfg.config.cameras[cam_idx].frames_per_image;
    }
  }
  if (frames < 1) frames = 1;
  if (frames > MAX_FRAMES) frames = MAX_FRAMES;
  return frames;
}

static int get_max_visual_frame_index(AppState* app)
{
  int sup_count = g_cfg.config.num_supervisors;
  if (sup_count < 1) sup_count = 1;
  if (sup_count > MAX_SUPERVISORS) sup_count = MAX_SUPERVISORS;

  if (app && app->work_mode == APP_MODE_EDIT) {
    int ctx = app->edit_supervisor_index;
    if (ctx < 0) ctx = 0;
    if (ctx >= sup_count) ctx = sup_count - 1;
    if (ctx >= 0) {
      int cam_idx = app_resolve_supervisor_camera_index(app, ctx);
      return get_frames_for_camera_config(app, cam_idx) - 1;
    }
  } else if (app) {
    int sel = -1;
    EnterCriticalSection(&app->status_lock);
    sel = app->selected_supervisor_index;
    LeaveCriticalSection(&app->status_lock);
    if (sel >= 0 && sel < sup_count) {
      int cam_idx = app_resolve_supervisor_camera_index(app, sel);
      return get_frames_for_camera_config(app, cam_idx) - 1;
    }
  }

  return get_frames_for_camera_config(app, app_resolve_supervisor_camera_index(app, 0)) - 1;
}

static void update_menu(HWND hwnd, AppState* app)
{
  HMENU hmenu = GetMenu(hwnd);
  if (!hmenu || !app) return;
  int batch_open = 0;
  int batch_suspended = 0;
  int selected_ctx = -1;
  int display_start = 0;
  int displayed_ctx[3] = {0};
  int display_count = 0;
  int display_total = 0;
  int recording_enabled = 0;
  EnterCriticalSection(&app->status_lock);
  batch_open = app->batch.open;
  batch_suspended = app->batch.suspended;
  selected_ctx = app->selected_supervisor_index;
  display_start = app->inspection_display_start;
  recording_enabled = app->record_images_enabled;
  LeaveCriticalSection(&app->status_lock);
  display_count = app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, &display_total);
  int has_selected_ctx = 0;
  for (int i = 0; i < display_count; ++i) {
    if (displayed_ctx[i] == selected_ctx) {
      has_selected_ctx = 1;
      break;
    }
  }

  if (app->running) {
    UINT exec_mode_state = (app->work_mode == APP_MODE_INSPECTION && has_selected_ctx) ? (MF_BYCOMMAND | MF_ENABLED)
                                                                    : (MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_BATCH_OPEN, MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_BATCH_CLOSE, MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_BATCH_RESUME, MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_BATCH_SUSPEND, MF_BYCOMMAND | MF_ENABLED);
    EnableMenuItem(hmenu, IDM_BATCH_SINGLE_CYCLE, MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_BATCH_CALIBRATION, exec_mode_state);
    EnableMenuItem(hmenu, IDM_BATCH_VERIFICATION, exec_mode_state);
    EnableMenuItem(hmenu, IDM_BATCH_TOGGLE_RECORDING, MF_BYCOMMAND | MF_ENABLED);
    EnableMenuItem(hmenu, IDM_MODE_EDIT, MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_RECIPE_NEW, MF_BYCOMMAND | MF_GRAYED);
  } else {
    EnableMenuItem(hmenu, IDM_BATCH_OPEN, batch_open ? MF_BYCOMMAND | MF_GRAYED : MF_BYCOMMAND | MF_ENABLED);
    EnableMenuItem(hmenu, IDM_BATCH_CLOSE, batch_open ? MF_BYCOMMAND | MF_ENABLED : MF_BYCOMMAND | MF_GRAYED);
    if (!batch_open) {
      EnableMenuItem(hmenu, IDM_BATCH_RESUME, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_SUSPEND, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_SINGLE_CYCLE,
                     (app->work_mode == APP_MODE_EDIT) ? (MF_BYCOMMAND | MF_ENABLED) : (MF_BYCOMMAND | MF_GRAYED));
      EnableMenuItem(hmenu, IDM_BATCH_CALIBRATION, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_VERIFICATION, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_TOGGLE_RECORDING,
                     recording_enabled ? (MF_BYCOMMAND | MF_ENABLED) : (MF_BYCOMMAND | MF_GRAYED));
    } else {
      EnableMenuItem(hmenu, IDM_BATCH_RESUME, MF_BYCOMMAND | MF_ENABLED);
      EnableMenuItem(hmenu, IDM_BATCH_SUSPEND, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_SINGLE_CYCLE,
                     (app->work_mode == APP_MODE_EDIT) ? (MF_BYCOMMAND | MF_ENABLED) : (MF_BYCOMMAND | MF_GRAYED));
      EnableMenuItem(hmenu, IDM_BATCH_CALIBRATION, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_VERIFICATION, MF_BYCOMMAND | MF_GRAYED);
      EnableMenuItem(hmenu, IDM_BATCH_TOGGLE_RECORDING,
                     recording_enabled ? (MF_BYCOMMAND | MF_ENABLED) : (MF_BYCOMMAND | MF_GRAYED));
    }
    EnableMenuItem(hmenu, IDM_MODE_EDIT, MF_BYCOMMAND | MF_ENABLED);
    EnableMenuItem(hmenu, IDM_RECIPE_NEW,
                   (!batch_open) ? (MF_BYCOMMAND | MF_ENABLED) : (MF_BYCOMMAND | MF_GRAYED));
  }

  CheckMenuItem(hmenu, IDM_VIEW_CHART_TREND,
                MF_BYCOMMAND | ((app->chart_view_mode == CHART_VIEW_TREND) ? MF_CHECKED : MF_UNCHECKED));
  CheckMenuItem(hmenu, IDM_VIEW_CHART_FRAMES,
                MF_BYCOMMAND | ((app->chart_view_mode == CHART_VIEW_FRAMES) ? MF_CHECKED : MF_UNCHECKED));
  CheckMenuItem(hmenu, IDM_MODE_INSPECTION,
                MF_BYCOMMAND | ((app->work_mode == APP_MODE_INSPECTION) ? MF_CHECKED : MF_UNCHECKED));
  CheckMenuItem(hmenu, IDM_MODE_EDIT,
                MF_BYCOMMAND | ((app->work_mode == APP_MODE_EDIT) ? MF_CHECKED : MF_UNCHECKED));
  CheckMenuItem(hmenu, IDM_BATCH_TOGGLE_RECORDING,
                MF_BYCOMMAND | (recording_enabled ? MF_CHECKED : MF_UNCHECKED));
  ModifyMenuW(hmenu, IDM_BATCH_TOGGLE_RECORDING, MF_BYCOMMAND | MF_STRING, IDM_BATCH_TOGGLE_RECORDING,
              recording_enabled ? L"Stop Images Recording During Cycle" : L"Start Images Recording During Cycle");

  {
    UINT display_state = (app->work_mode == APP_MODE_INSPECTION && display_total > 3)
                           ? (MF_BYCOMMAND | MF_ENABLED)
                           : (MF_BYCOMMAND | MF_GRAYED);
    EnableMenuItem(hmenu, IDM_VIEW_DISPLAY_PREV, display_state);
    EnableMenuItem(hmenu, IDM_VIEW_DISPLAY_NEXT, display_state);
  }
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  AppState* app = (AppState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

  switch (msg)
  {
    case WM_CREATE:
    {
      CREATESTRUCTW* cs = (CREATESTRUCTW*)lparam;
      app = (AppState*)cs->lpCreateParams;
      app->hwnd = hwnd;
      InitializeCriticalSection(&app->status_lock);
      InitializeCriticalSection(&app->cycle_snapshot_lock);
      InitializeCriticalSection(&app->record_lock);
      render_init(app, hwnd);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
      return 0;
    }
    case WM_PAINT:
    {
      PAINTSTRUCT ps;
      HDC hdc = BeginPaint(hwnd, &ps);
      if (app) app_on_paint(app, hdc);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
    {
      UINT w = LOWORD(lparam);
      UINT h = HIWORD(lparam);
      render_resize(app, w, h);
      return 0;
    }
    case WM_LBUTTONDOWN:
    {
      if (app && app->work_mode == APP_MODE_INSPECTION) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        (void)h;
        if (w > 0) {
          int displayed_ctx[3] = {0};
          int display_start = 0;
          int display_count = 0;
          EnterCriticalSection(&app->status_lock);
          display_start = app->inspection_display_start;
          LeaveCriticalSection(&app->status_lock);
          display_count = app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, NULL);
          int x = (int)(short)LOWORD(lparam);
          if (x >= 0) {
            int col_w = w / 4;
            if (col_w > 0) {
              int col = x / col_w;
              if (col >= 0 && col < display_count) {
                EnterCriticalSection(&app->status_lock);
                app->selected_supervisor_index = displayed_ctx[col];
                LeaveCriticalSection(&app->status_lock);
                {
                  int max_idx = get_max_visual_frame_index(app);
                  if (app->visual_frame_index > max_idx) app->visual_frame_index = max_idx;
                }
                update_menu(hwnd, app);
                InvalidateRect(hwnd, NULL, FALSE);
              }
            }
          }
        }
      }
      return 0;
    }
    case WM_KEYDOWN:
    {
      if (app && wparam == VK_ESCAPE) {
        int changed = 0;
        EnterCriticalSection(&app->status_lock);
        if (app->verification.popup_visible) {
          app->verification.popup_visible = 0;
          changed = 1;
        }
        LeaveCriticalSection(&app->status_lock);
        if (changed) {
          InvalidateRect(hwnd, NULL, FALSE);
          return 0;
        }
      }
      break;
    }
    case APP_MSG_CALIBRATION_PROMPT:
    {
      if (app) {
        app_handle_calibration_prompt(app);
        InvalidateRect(hwnd, NULL, FALSE);
      }
      return 0;
    }
    case WM_DESTROY:
    {
      if (app) {
        app_stop(app);
        app_clear_images(app);
        DeleteCriticalSection(&app->record_lock);
        DeleteCriticalSection(&app->cycle_snapshot_lock);
        DeleteCriticalSection(&app->status_lock);
      }
      render_shutdown(app);
      PostQuitMessage(0);
      return 0;
    }
    case WM_COMMAND:
    {
      switch (LOWORD(wparam)) {
        case IDM_RECIPE_NEW:
          if (app) {
            int can_create = 0;
            int batch_open_local = 0;
            int running_local = app->running;
            EnterCriticalSection(&app->status_lock);
            batch_open_local = app->batch.open;
            LeaveCriticalSection(&app->status_lock);
            can_create = (!running_local && !batch_open_local) ? 1 : 0;
            if (!can_create) {
              MessageBoxW(hwnd, L"New recipe can be created only when batch is CLOSED and inspection is STOPPED.",
                          L"New Recipe", MB_ICONWARNING | MB_OK);
              update_menu(hwnd, app);
              return 0;
            }
            wchar_t recipe_name[64] = {0};
            wchar_t supervisor_type_unique_id[64] = {0};
            if (prompt_new_recipe_inputs(hwnd, recipe_name, sizeof(recipe_name) / sizeof(wchar_t),
                                         supervisor_type_unique_id, sizeof(supervisor_type_unique_id) / sizeof(wchar_t))) {
              wchar_t recipe_path[MAX_PATH] = {0};
              CreateDirectoryW(L"recipes", NULL);
              build_recipe_output_path(recipe_name, recipe_path, sizeof(recipe_path) / sizeof(wchar_t));
              if (!recipe_write_new(recipe_path, recipe_name, supervisor_type_unique_id, &g_cfg)) {
                MessageBoxW(hwnd, L"Failed to create recipe file.", L"New Recipe", MB_ICONERROR | MB_OK);
              } else {
                recipe_set_defaults(&g_cfg);
                if (!recipe_load(recipe_path, &g_cfg)) {
                  MessageBoxW(hwnd, L"Recipe file created but failed to load.", L"New Recipe", MB_ICONWARNING | MB_OK);
                } else {
                  MessageBoxW(hwnd, L"New recipe created and loaded.", L"New Recipe", MB_ICONINFORMATION | MB_OK);
                }
              }
              update_menu(hwnd, app);
              InvalidateRect(hwnd, NULL, FALSE);
            }
          }
          return 0;
        case IDM_BATCH_OPEN:
          if (app) {
            wchar_t batch_code[64] = {0};
            wchar_t recipe_code[64] = {0};
            wchar_t recipe_path[MAX_PATH] = {0};
            if (prompt_batch_open_inputs(hwnd,
                                         batch_code, sizeof(batch_code) / sizeof(wchar_t),
                                         recipe_code, sizeof(recipe_code) / sizeof(wchar_t),
                                         recipe_path, sizeof(recipe_path) / sizeof(wchar_t))) {
              recipe_set_defaults(&g_cfg);
              if (!recipe_load(recipe_path, &g_cfg)) {
                MessageBoxW(hwnd, L"Selected recipe file could not be loaded.", L"Open Batch", MB_ICONERROR | MB_OK);
                update_menu(hwnd, app);
                return 0;
              }
              batch_open(app);
              EnterCriticalSection(&app->status_lock);
              _snwprintf_s(app->batch.code, sizeof(app->batch.code) / sizeof(wchar_t), _TRUNCATE, L"%s", batch_code);
              LeaveCriticalSection(&app->status_lock);
              batch_save(app, BATCH_FILE_NAME);
              batch_certificate_open(app, batch_code, recipe_code);
              batch_certificate_save(app, BATCH_CERTIFICATE_FILE_NAME);
              update_menu(hwnd, app);
              InvalidateRect(hwnd, NULL, FALSE);
            }
          }
          return 0;
        case IDM_BATCH_RESUME:
          if (app) {
            app->work_mode = APP_MODE_INSPECTION;
            app_set_exec_mode(app, INSPECTION_EXEC_NORMAL);
            batch_resume(app);
            shift_resume(app);
            batch_certificate_resume(app);
            shift_report_resume(app);
            app_start(app);
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_BATCH_SUSPEND:
          if (app) {
            app_stop(app);
            batch_suspend(app);
            shift_suspend(app);
            batch_certificate_suspend(app);
            shift_report_suspend(app);
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_BATCH_CLOSE:
          if (app) {
            batch_certificate_close(app, BATCH_CERTIFICATE_HISTORY_NAME);
            batch_certificate_reset(&app->batch_certificate);
            batch_certificate_save(app, BATCH_CERTIFICATE_FILE_NAME);
            batch_close(app);
            shift_on_batch_close(app);
            shift_report_on_batch_close(app);
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_BATCH_SINGLE_CYCLE:
          if (app) {
            app->work_mode = APP_MODE_EDIT;
            app_run_single_cycle(app);
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_BATCH_CALIBRATION:
          if (app && app->running) {
            app_set_exec_mode(app, INSPECTION_EXEC_CALIBRATION);
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_BATCH_VERIFICATION:
          if (app && app->running) {
            app_set_exec_mode(app, INSPECTION_EXEC_VERIFICATION);
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_BATCH_TOGGLE_RECORDING:
          if (app) {
            int recording_now = app_is_image_recording(app);
            if (recording_now) {
              app_set_image_recording(app, 0);
            } else {
              if (!app->running) {
                MessageBoxW(hwnd, L"Image recording can be started only while cycle is running.",
                            L"Image Recording", MB_ICONINFORMATION | MB_OK);
              } else if (!app_set_image_recording(app, 1)) {
                MessageBoxW(hwnd, L"Failed to start image recording session.",
                            L"Image Recording", MB_ICONERROR | MB_OK);
              }
            }
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_MODE_INSPECTION:
          if (app) {
            app->work_mode = APP_MODE_INSPECTION;
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_MODE_EDIT:
          if (app) {
            if (app->running) {
              app_stop(app);
            }
            app->work_mode = APP_MODE_EDIT;
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_CHART_TREND:
          if (app) {
            app->chart_view_mode = CHART_VIEW_TREND;
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_CHART_FRAMES:
          if (app) {
            app->chart_view_mode = CHART_VIEW_FRAMES;
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_FRAME_PREV:
          if (app) {
            if (app->visual_frame_index > 0) app->visual_frame_index--;
            if (!app->running && app->work_mode == APP_MODE_EDIT) {
              app_run_single_cycle(app);
            }
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_FRAME_NEXT:
          if (app) {
            int max_idx = get_max_visual_frame_index(app);
            if (app->visual_frame_index < max_idx) app->visual_frame_index++;
            if (!app->running && app->work_mode == APP_MODE_EDIT) {
              app_run_single_cycle(app);
            }
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_CONTEXT_PREV:
          if (app) {
            if (app->work_mode == APP_MODE_EDIT) {
              if (app->edit_supervisor_index > 0) app->edit_supervisor_index--;
              {
                int max_idx = get_max_visual_frame_index(app);
                if (app->visual_frame_index > max_idx) app->visual_frame_index = max_idx;
              }
              if (!app->running) app_run_single_cycle(app);
            } else {
              int displayed_ctx[3] = {0};
              int display_start = 0;
              int display_count = 0;
              EnterCriticalSection(&app->status_lock);
              display_start = app->inspection_display_start;
              LeaveCriticalSection(&app->status_lock);
              display_count = app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, NULL);
              EnterCriticalSection(&app->status_lock);
              if (display_count > 0) {
                int sel = app->selected_supervisor_index;
                int pos = -1;
                for (int i = 0; i < display_count; ++i) {
                  if (displayed_ctx[i] == sel) {
                    pos = i;
                    break;
                  }
                }
                if (pos < 0) pos = 0;
                else if (pos > 0) pos -= 1;
                app->selected_supervisor_index = displayed_ctx[pos];
              }
              LeaveCriticalSection(&app->status_lock);
              {
                int max_idx = get_max_visual_frame_index(app);
                if (app->visual_frame_index > max_idx) app->visual_frame_index = max_idx;
              }
            }
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_CONTEXT_NEXT:
          if (app) {
            int max_sup = g_cfg.config.num_supervisors;
            if (max_sup < 1) max_sup = 1;
            if (app->work_mode == APP_MODE_EDIT) {
              if (app->edit_supervisor_index < max_sup - 1) app->edit_supervisor_index++;
              {
                int max_idx = get_max_visual_frame_index(app);
                if (app->visual_frame_index > max_idx) app->visual_frame_index = max_idx;
              }
              if (!app->running) app_run_single_cycle(app);
            } else {
              int displayed_ctx[3] = {0};
              int display_start = 0;
              int display_count = 0;
              EnterCriticalSection(&app->status_lock);
              display_start = app->inspection_display_start;
              LeaveCriticalSection(&app->status_lock);
              display_count = app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, NULL);
              EnterCriticalSection(&app->status_lock);
              if (display_count > 0) {
                int sel = app->selected_supervisor_index;
                int pos = -1;
                for (int i = 0; i < display_count; ++i) {
                  if (displayed_ctx[i] == sel) {
                    pos = i;
                    break;
                  }
                }
                if (pos < 0) pos = 0;
                else if (pos < display_count - 1) pos += 1;
                app->selected_supervisor_index = displayed_ctx[pos];
              }
              LeaveCriticalSection(&app->status_lock);
              {
                int max_idx = get_max_visual_frame_index(app);
                if (app->visual_frame_index > max_idx) app->visual_frame_index = max_idx;
              }
            }
            update_menu(hwnd, app);
            InvalidateRect(hwnd, NULL, FALSE);
          }
          return 0;
        case IDM_VIEW_DISPLAY_PREV:
          if (app && app->work_mode == APP_MODE_INSPECTION) {
            int display_start = 0;
            int display_total = 0;
            int displayed_ctx[3] = {0};
            EnterCriticalSection(&app->status_lock);
            display_start = app->inspection_display_start;
            LeaveCriticalSection(&app->status_lock);
            (void)app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, &display_total);
            if (display_total > 3) {
              int max_start = display_total - 3;
              int new_start = clamp_int(display_start - 1, 0, max_start);
              EnterCriticalSection(&app->status_lock);
              app->inspection_display_start = new_start;
              LeaveCriticalSection(&app->status_lock);
              update_menu(hwnd, app);
              InvalidateRect(hwnd, NULL, FALSE);
            }
          }
          return 0;
        case IDM_VIEW_DISPLAY_NEXT:
          if (app && app->work_mode == APP_MODE_INSPECTION) {
            int display_start = 0;
            int display_total = 0;
            int displayed_ctx[3] = {0};
            EnterCriticalSection(&app->status_lock);
            display_start = app->inspection_display_start;
            LeaveCriticalSection(&app->status_lock);
            (void)app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, &display_total);
            if (display_total > 3) {
              int max_start = display_total - 3;
              int new_start = clamp_int(display_start + 1, 0, max_start);
              EnterCriticalSection(&app->status_lock);
              app->inspection_display_start = new_start;
              LeaveCriticalSection(&app->status_lock);
              update_menu(hwnd, app);
              InvalidateRect(hwnd, NULL, FALSE);
            }
          }
          return 0;
        case IDM_EXIT:
          DestroyWindow(hwnd);
          return 0;
      }
      break;
    }
  }

  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE prev, PWSTR cmd, int show)
{
  (void)prev; (void)cmd;

  config_set_defaults(&g_cfg);
  if (!config_load(CONFIG_FILE_NAME, &g_cfg)) {
    OutputDebugStringW(L"Config file not found or invalid. Using defaults.\\n");
  }

  WNDCLASSW wc = {0};
  wc.lpfnWndProc = wnd_proc;
  wc.hInstance = hinst;
  wc.lpszClassName = kClassName;
  wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);

  if (!RegisterClassW(&wc)) {
    return 0;
  }

  static AppState app;
  ZeroMemory(&app, sizeof(app));
  app.visual_frame_index = 0;
  app.inspection_display_start = 0;
  app.edit_supervisor_index = 0;
  app.selected_supervisor_index = -1;
  app.work_mode = APP_MODE_INSPECTION;
  app.exec_mode = INSPECTION_EXEC_NORMAL;
  app.exec_mode_supervisor_index = -1;
  app.exec_mode_cycles_left = 0;
  app.verification.collect_done = 0;
  app.verification.popup_visible = 0;
  app.verification.popup_supervisor_index = -1;
  app.verification.popup_meas_count = 0;
  app.verification.popup_pass = 0;
  app.verification.collect_highlight_cycles_left = 0;
  app.calibration.supervisor_index = -1;
  app.calibration.raw_valid = 0;
  app.calibration.raw_px = 0.0;
  app.calibration.prompt_pending = 0;
  app.calibration.prompt_showing = 0;
  app.chart_view_mode = CHART_VIEW_TREND;

  HMENU hmenu = CreateMenu();
  HMENU hfile = CreatePopupMenu();
  AppendMenuW(hfile, MF_STRING, IDM_RECIPE_NEW,  L"New Recipe...");
  AppendMenuW(hfile, MF_SEPARATOR, 0, NULL);
  AppendMenuW(hfile, MF_STRING, IDM_EXIT,  L"Exit");
  AppendMenuW(hmenu, MF_POPUP, (UINT_PTR)hfile, L"File");

  HMENU hbatch = CreatePopupMenu();
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_OPEN, L"Open");
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_RESUME, L"Resume");
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_SUSPEND, L"Suspend");
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_CLOSE, L"Close");
  AppendMenuW(hbatch, MF_SEPARATOR, 0, NULL);
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_CALIBRATION, L"Start Calibration");
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_VERIFICATION, L"Start Verification");
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_TOGGLE_RECORDING, L"Record Images During Cycle");
  AppendMenuW(hbatch, MF_SEPARATOR, 0, NULL);
  AppendMenuW(hbatch, MF_STRING, IDM_BATCH_SINGLE_CYCLE, L"Single Cycle (Edit)");
  AppendMenuW(hmenu, MF_POPUP, (UINT_PTR)hbatch, L"Batch");

  HMENU hmode = CreatePopupMenu();
  AppendMenuW(hmode, MF_STRING, IDM_MODE_INSPECTION, L"Inspection");
  AppendMenuW(hmode, MF_STRING, IDM_MODE_EDIT, L"Edit");
  AppendMenuW(hmenu, MF_POPUP, (UINT_PTR)hmode, L"Mode");

  HMENU hview = CreatePopupMenu();
  AppendMenuW(hview, MF_STRING, IDM_VIEW_CHART_TREND, L"Chart: Trend");
  AppendMenuW(hview, MF_STRING, IDM_VIEW_CHART_FRAMES, L"Chart: Frames");
  AppendMenuW(hview, MF_SEPARATOR, 0, NULL);
  AppendMenuW(hview, MF_STRING, IDM_VIEW_FRAME_PREV, L"Frame: Previous\tCtrl+Left");
  AppendMenuW(hview, MF_STRING, IDM_VIEW_FRAME_NEXT, L"Frame: Next\tCtrl+Right");
  AppendMenuW(hview, MF_SEPARATOR, 0, NULL);
  AppendMenuW(hview, MF_STRING, IDM_VIEW_CONTEXT_PREV, L"Context: Previous\tCtrl+Up");
  AppendMenuW(hview, MF_STRING, IDM_VIEW_CONTEXT_NEXT, L"Context: Next\tCtrl+Down");
  AppendMenuW(hview, MF_SEPARATOR, 0, NULL);
  AppendMenuW(hview, MF_STRING, IDM_VIEW_DISPLAY_PREV, L"Displayed Supervisors: Previous");
  AppendMenuW(hview, MF_STRING, IDM_VIEW_DISPLAY_NEXT, L"Displayed Supervisors: Next");
  AppendMenuW(hmenu, MF_POPUP, (UINT_PTR)hview, L"View");

  HWND hwnd = CreateWindowExW(
      0, kClassName, L"Machine Vision Inspection",
      WS_OVERLAPPEDWINDOW | WS_VISIBLE,
      CW_USEDEFAULT, CW_USEDEFAULT, 1920, 1080,
      NULL, hmenu, hinst, &app);

  if (!hwnd) {
    return 0;
  }

  ACCEL accels[] = {
    { FCONTROL | FVIRTKEY, VK_LEFT, IDM_VIEW_FRAME_PREV },
    { FCONTROL | FVIRTKEY, VK_RIGHT, IDM_VIEW_FRAME_NEXT },
    { FCONTROL | FVIRTKEY, VK_UP, IDM_VIEW_CONTEXT_PREV },
    { FCONTROL | FVIRTKEY, VK_DOWN, IDM_VIEW_CONTEXT_NEXT }
  };
  HACCEL haccel = CreateAcceleratorTableW(accels, (int)(sizeof(accels) / sizeof(accels[0])));

  // Load persisted batch state now that the critical section is initialized.
  batch_load(&app, BATCH_FILE_NAME);
  batch_certificate_load(&app, BATCH_CERTIFICATE_FILE_NAME);
  shift_load(&app, SHIFT_FILE_NAME);
  shift_report_load(&app, SHIFT_REPORT_FILE_NAME);
  {
    int batch_open = 0;
    EnterCriticalSection(&app.status_lock);
    batch_open = app.batch.open;
    LeaveCriticalSection(&app.status_lock);

    if (!batch_open) {
      EnterCriticalSection(&app.status_lock);
      batch_certificate_reset(&app.batch_certificate);
      shift_reset(&app.shift);
      shift_report_reset(&app.shift_report);
      app.shift_report.current = 0;
      app.shift_report.suspended = 0;
      LeaveCriticalSection(&app.status_lock);

      batch_certificate_save(&app, BATCH_CERTIFICATE_FILE_NAME);
      shift_save(&app, SHIFT_FILE_NAME);
      shift_report_save(&app, SHIFT_REPORT_FILE_NAME);
    } else {
      int current_shift = shift_update_current(&app);
      shift_report_update_current(&app, current_shift);
    }
  }

  if (!load_recipe_for_open_batch(&app)) {
    recipe_set_defaults(&g_cfg);
  }

  // Start stopped; user controls via menu
  update_menu(hwnd, &app);

  ShowWindow(hwnd, show);

  MSG msg;
  while (GetMessageW(&msg, NULL, 0, 0) > 0) {
    if (!TranslateAcceleratorW(hwnd, haccel, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  if (haccel) {
    DestroyAcceleratorTable(haccel);
  }

  return 0;
}



