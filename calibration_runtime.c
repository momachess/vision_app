#include "calibration_runtime.h"
#include "app.h"
#include "config.h"

enum {
  IDC_CAL_MM_EDIT = 5001,
  IDC_CAL_MM_OK = 5002,
  IDC_CAL_MM_CANCEL = 5003
};

typedef struct CalibInputState {
  HWND hwnd;
  HWND edit;
  int done;
  int accepted;
  double value_mm;
} CalibInputState;

static LRESULT CALLBACK calib_input_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
  CalibInputState* st = (CalibInputState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  switch (msg) {
  case WM_NCCREATE:
  {
    CREATESTRUCTW* cs = (CREATESTRUCTW*)lparam;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    return TRUE;
  }
  case WM_CREATE:
  {
    st = (CalibInputState*)((CREATESTRUCTW*)lparam)->lpCreateParams;
    if (!st) return -1;
    CreateWindowW(L"STATIC", L"Insert manual measurement (mm):",
                  WS_CHILD | WS_VISIBLE,
                  14, 14, 280, 20,
                  hwnd, NULL, NULL, NULL);
    st->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                               14, 40, 280, 24,
                               hwnd, (HMENU)(INT_PTR)IDC_CAL_MM_EDIT, NULL, NULL);
    CreateWindowW(L"BUTTON", L"OK",
                  WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                  72, 78, 72, 26,
                  hwnd, (HMENU)(INT_PTR)IDC_CAL_MM_OK, NULL, NULL);
    CreateWindowW(L"BUTTON", L"Cancel",
                  WS_CHILD | WS_VISIBLE,
                  164, 78, 72, 26,
                  hwnd, (HMENU)(INT_PTR)IDC_CAL_MM_CANCEL, NULL, NULL);
    if (st->edit) SetFocus(st->edit);
    return 0;
  }
  case WM_COMMAND:
  {
    int id = LOWORD(wparam);
    if (id == IDC_CAL_MM_OK) {
      wchar_t text[64];
      text[0] = L'\0';
      if (st && st->edit) GetWindowTextW(st->edit, text, (int)(sizeof(text) / sizeof(wchar_t)));
      wchar_t* end = NULL;
      double v = wcstod(text, &end);
      if (end == text || v <= 0.0) {
        MessageBoxW(hwnd, L"Please insert a valid value in millimeters (> 0).", L"Calibration", MB_ICONWARNING | MB_OK);
        return 0;
      }
      if (st) {
        st->value_mm = v;
        st->accepted = 1;
        st->done = 1;
      }
      DestroyWindow(hwnd);
      return 0;
    }
    if (id == IDC_CAL_MM_CANCEL) {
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

static int prompt_calibration_mm(HWND owner, double* out_mm)
{
  if (!out_mm) return 0;
  out_mm[0] = 0.0;

  static int class_registered = 0;
  if (!class_registered) {
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = calib_input_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VisionCalibInputDlg";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      return 0;
    }
    class_registered = 1;
  }

  CalibInputState st = {0};
  int w = 310;
  int h = 150;
  int x = CW_USEDEFAULT;
  int y = CW_USEDEFAULT;
  if (owner) {
    RECT rc = {0};
    GetWindowRect(owner, &rc);
    x = rc.left + ((rc.right - rc.left) - w) / 2;
    y = rc.top + ((rc.bottom - rc.top) - h) / 2;
  }

  HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME,
                             L"VisionCalibInputDlg",
                             L"Calibration - Manual Measurement",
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

  if (st.accepted) {
    *out_mm = st.value_mm;
    return 1;
  }
  return 0;
}

void calibration_update_exec(AppState* app, int* skip_batch_shift_update, int* force_reject_sample, int* post_calibration_prompt)
{
  if (!app) return;
  if (skip_batch_shift_update) *skip_batch_shift_update = 0;
  if (force_reject_sample) *force_reject_sample = 0;
  if (post_calibration_prompt) *post_calibration_prompt = 0;
  if (app->exec_mode != INSPECTION_EXEC_CALIBRATION) return;

  if (app->exec_mode_cycles_left == 5) {
    int cctx = app->exec_mode_supervisor_index;
    if (skip_batch_shift_update) *skip_batch_shift_update = 1;
    if (force_reject_sample) *force_reject_sample = 1;
    if (cctx >= 0 && cctx < MAX_SUPERVISORS) {
      int mcount = g_cfg.recipe.supervisors[cctx].num_meas;
      double sf = g_cfg.config.supervisors[cctx].scale_factor;
      if (sf <= 0.0) sf = 1.0;
      if (mcount > 0 && app->sup_rt[cctx].has_result) {
        app->calibration.supervisor_index = cctx;
      app->calibration.raw_px = app->sup_rt[cctx].meas[0].result.output / sf;
        app->calibration.raw_valid = (app->calibration.raw_px > 0.0) ? 1 : 0;
      } else {
        app->calibration.raw_valid = 0;
      }
    }
  }

  if (app->exec_mode_cycles_left > 0) {
    app->exec_mode_cycles_left -= 1;
  }
  if (app->exec_mode_cycles_left <= 0) {
    app->exec_mode = INSPECTION_EXEC_NORMAL;
    app->exec_mode_supervisor_index = -1;
    app->exec_mode_cycles_left = 0;
    if (app->calibration.raw_valid && !app->calibration.prompt_pending && !app->calibration.prompt_showing) {
      app->calibration.prompt_pending = 1;
      if (post_calibration_prompt) *post_calibration_prompt = 1;
    }
  }
}

void app_handle_calibration_prompt(AppState* app)
{
  if (!app) return;

  int ctx = -1;
  double raw_px = 0.0;
  EnterCriticalSection(&app->status_lock);
  if (!app->calibration.prompt_pending || app->calibration.prompt_showing || !app->calibration.raw_valid) {
    LeaveCriticalSection(&app->status_lock);
    return;
  }
  app->calibration.prompt_pending = 0;
  app->calibration.prompt_showing = 1;
  ctx = app->calibration.supervisor_index;
  raw_px = app->calibration.raw_px;
  LeaveCriticalSection(&app->status_lock);

  double manual_mm = 0.0;
  if (ctx >= 0 && raw_px > 0.0 && prompt_calibration_mm(app->hwnd, &manual_mm)) {
    double new_sf = manual_mm / raw_px;
    if (new_sf > 0.0) {
      g_cfg.config.supervisors[ctx].scale_factor = new_sf;
      if (!config_save(CONFIG_FILE_NAME, &g_cfg)) {
        log_error(L"Failed to persist modified config parameters to config.yaml");
      }
    }
  }

  EnterCriticalSection(&app->status_lock);
  app->calibration.prompt_showing = 0;
  LeaveCriticalSection(&app->status_lock);
}




