#include "render.h"
#include "app.h"
#include "app_cycle_snapshot.h"

#include <stdlib.h>
#include "d2d_renderer.h"
#define CHART_SAMPLES MAX_HIST_COUNT
static D2DRenderContext* render_state_from_app(const AppState* app)
{
  return app ? (D2DRenderContext*)app->render_ctx : NULL;
}
static D2DRenderContext* rs = NULL;
static double g_last_render_ms = 0.0;
static void draw_text_line(float x, float* y, const wchar_t* text, ID2D1Brush* brush)
{
  d2d_render_draw_text_line(rs, x, y, text, brush);
}

static const wchar_t* fallback_algo_name(const wchar_t* algo_id)
{
  if (!algo_id || algo_id[0] == L'\0') return L"MeanDist";
  if (_wcsicmp(algo_id, L"min_distance") == 0) return L"MinDist";
  if (_wcsicmp(algo_id, L"max_distance") == 0) return L"MaxDist";
  return L"MeanDist";
}

static const wchar_t* gauge_quality_label(int quality_class)
{
  switch (quality_class) {
  case GAUGE_QUALITY_LOW: return L"LOW";
  case GAUGE_QUALITY_IN_RANGE: return L"IN_RANGE";
  case GAUGE_QUALITY_HIGH: return L"HIGH";
  default: return L"UNKNOWN";
  }
}

static const wchar_t* measurement_result_label(MeasurementResultClass cls)
{
  switch (cls) {
  case MEAS_RESULT_PASS: return L"PASS";
  case MEAS_RESULT_LOW:  return L"LOW";
  case MEAS_RESULT_HIGH: return L"HIGH";
  case MEAS_RESULT_FAIL:
  default:               return L"FAIL";
  }
}

static ID2D1Brush* measurement_result_brush(MeasurementResultClass cls)
{
  switch (cls) {
  case MEAS_RESULT_PASS: return d2d_render_get_brush(rs, D2D_RENDER_BRUSH_PASS);
  case MEAS_RESULT_LOW:
  case MEAS_RESULT_HIGH:
  case MEAS_RESULT_FAIL:
  default:               return d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FAIL);
  }
}

static void make_supervisor_label(int ctx, wchar_t* out, size_t out_count)
{
  if (!out || out_count == 0) return;
  out[0] = L'\0';
  if (ctx >= 0 && ctx < MAX_SUPERVISORS && g_cfg.config.supervisors[ctx].name[0] != L'\0') {
    _snwprintf_s(out, out_count, _TRUNCATE, L"%s", g_cfg.config.supervisors[ctx].name);
    return;
  }
  _snwprintf_s(out, out_count, _TRUNCATE, L"Context %d", ctx + 1);
}

int render_init(AppState* app, HWND hwnd)
{
  D2DRenderContext* state = NULL;
  if (!app || !hwnd) return 0;
  if (app->render_ctx) {
    render_shutdown(app);
  }
  if (!d2d_render_create(&state, hwnd)) return 0;
  app->render_ctx = state;
  rs = state;
  return 1;
}

void render_shutdown(AppState* app)
{
  if (!app) return;
  rs = render_state_from_app(app);
  if (!rs) return;
  d2d_render_destroy(&rs);
  app->render_ctx = NULL;
}

void render_resize(AppState* app, UINT width, UINT height)
{
  rs = render_state_from_app(app);
  if (!rs) return;
  d2d_render_resize(rs, width, height);
}

static void draw_bgra_image(const Image32u* img, float x, float y, float w, float h)
{
  d2d_render_draw_bgra_image(rs, img, x, y, w, h);
}

static void draw_rect(float img_x, float img_y, float img_w, float img_h, const RectI32* roi, uint32_t src_w, uint32_t src_h, ID2D1Brush* brush)
{
  int32_t roi_x = roi ? roi->x : 0;
  int32_t roi_y = roi ? roi->y : 0;
  int32_t roi_w = roi ? roi->w : 0;
  int32_t roi_h = roi ? roi->h : 0;
  if (roi_w <= 0) roi_w = (int32_t)src_w;
  if (roi_h <= 0) roi_h = (int32_t)src_h;
  if (roi_x < 0) roi_x = 0;
  if (roi_y < 0) roi_y = 0;
  if ((uint32_t)roi_x >= src_w || (uint32_t)roi_y >= src_h) return;
  if ((uint64_t)roi_x + (uint64_t)roi_w > src_w) roi_w = (int32_t)(src_w - (uint32_t)roi_x);
  if ((uint64_t)roi_y + (uint64_t)roi_h > src_h) roi_h = (int32_t)(src_h - (uint32_t)roi_y);

  float sx = img_w / (float)src_w;
  float sy = img_h / (float)src_h;
  float x = img_x + roi_x * sx;
  float y = img_y + roi_y * sy;
  float w = (float)((uint32_t)roi_w) * sx;
  float h = (float)((uint32_t)roi_h) * sy;
  d2d_render_draw_rect(rs, x, y, w, h, brush, 1.0f);
}

static void draw_line(float x0, float y0, float x1, float y1, ID2D1Brush* brush, float w)
{
  d2d_render_draw_line(rs, x0, y0, x1, y1, brush, w);
}

static void draw_rounded_panel(float x, float y, float w, float h, ID2D1Brush* brush)
{
  if (w <= 2.0f || h <= 2.0f) return;
  d2d_render_draw_rounded_rect(rs, x, y, w, h, 8.0f, 8.0f, brush, 1.0f);
}

static void draw_edge_line(float img_x, float img_y, float img_w, float img_h, double edge_x, int32_t roi_y, int32_t roi_h, uint32_t src_w, uint32_t src_h, ID2D1Brush* brush)
{
  if (edge_x < 0.0) return;
  if (roi_h <= 0) roi_h = (int32_t)src_h;
  if (roi_y < 0) roi_y = 0;
  if ((uint32_t)roi_y >= src_h) return;
  if ((uint64_t)roi_y + (uint64_t)roi_h > src_h) roi_h = (int32_t)(src_h - (uint32_t)roi_y);
  float sx = img_w / (float)src_w;
  float sy = img_h / (float)src_h;
  float x = img_x + (float)edge_x * sx;
  float y0 = img_y + roi_y * sy;
  float y1 = img_y + (roi_y + roi_h) * sy;
  draw_line(x, y0, x, y1, brush, 1.0f);
}

static void draw_edge_fit_line(float img_x, float img_y, float img_w, float img_h, double m, double b, int32_t roi_y, int32_t roi_h, uint32_t src_w, uint32_t src_h, ID2D1Brush* brush)
{
  if (roi_h <= 0) roi_h = (int32_t)src_h;
  if (roi_y < 0) roi_y = 0;
  if ((uint32_t)roi_y >= src_h) return;
  if ((uint64_t)roi_y + (uint64_t)roi_h > src_h) roi_h = (int32_t)(src_h - (uint32_t)roi_y);
  double y0 = (double)roi_y;
  double y1 = (double)(roi_y + roi_h);
  double x0 = m * y0 + b;
  double x1 = m * y1 + b;
  float sx = img_w / (float)src_w;
  float sy = img_h / (float)src_h;
  draw_line(img_x + (float)x0 * sx, img_y + (float)y0 * sy, img_x + (float)x1 * sx, img_y + (float)y1 * sy, brush, 1.0f);
}

static void draw_reference_marker(float img_x, float img_y, float img_w, float img_h, double ref_x, double ref_y, uint32_t src_w, uint32_t src_h, ID2D1Brush* brush)
{
  if (src_w == 0 || src_h == 0) return;
  if (ref_x < 0.0 || ref_y < 0.0) return;
  float sx = img_w / (float)src_w;
  float sy = img_h / (float)src_h;
  float px = img_x + (float)ref_x * sx;
  float py = img_y + (float)ref_y * sy;
  float r = 6.0f;
  d2d_render_draw_ellipse(rs, px, py, r, r, brush, 2.0f);
  draw_line(px - 10.0f, py, px + 10.0f, py, brush, 1.0f);
  draw_line(px, py - 10.0f, px, py + 10.0f, brush, 1.0f);
}

static void draw_chart(float x, float y, float w, float h, const double* hist, const int* hist_pos,
                       int head, int count, int history_capacity,
                       double min_lim, double max_lim, int machine_positions, int current_position)
{
  d2d_render_draw_rect(rs, x, y, w, h, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);
  history_capacity = clamp_int(history_capacity, 1, CHART_SAMPLES);
  if (count < 0) count = 0;
  if (count > history_capacity) count = history_capacity;
  if (head < 0) head = 0;
  if (head >= history_capacity) head %= history_capacity;
  if (machine_positions < 1) machine_positions = 36;
  if (machine_positions > 48) machine_positions = 48;
  if (machine_positions > 1) {
    float dx = (w - 2.0f) / (float)(machine_positions - 1);
    for (int p = 0; p < machine_positions; ++p) {
      float tx = x + 1.0f + dx * (float)p;
      draw_line(tx, y + 1.0f, tx, y + h - 1.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 0.3f);
    }
  }
  if (current_position >= 1 && current_position <= machine_positions && machine_positions > 1) {
    float dx = (w - 2.0f) / (float)(machine_positions - 1);
    float tx = x + 1.0f + dx * (float)(current_position - 1);
    draw_line(tx, y + 1.0f, tx, y + h - 1.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD), 1.0f);
  }
  if (count <= 1) return;

  double min_v = min_lim;
  double max_v = max_lim;
  if (!(min_lim < max_lim)) {
    int idx_first = (head - count + history_capacity) % history_capacity;
    min_v = hist[idx_first];
    max_v = hist[idx_first];
    for (int i = 1; i < count; ++i) {
      double v = hist[(head - count + i + history_capacity) % history_capacity];
      if (v < min_v) min_v = v;
      if (v > max_v) max_v = v;
    }
  }
  if (max_v <= min_v) max_v = min_v + 1.0;

  if (min_lim < max_lim) {
    double span = max_lim - min_lim;
    double mid = (max_lim + min_lim) * 0.5;
    double target_span = span / 0.8;
    min_v = mid - target_span * 0.5;
    max_v = mid + target_span * 0.5;
    double sy = (h - 2.0) / (max_v - min_v);
    float y_min = y + h - 1.0f - (float)((min_lim - min_v) * sy);
    float y_max = y + h - 1.0f - (float)((max_lim - min_v) * sy);
    draw_line(x + 1.0f, y_min, x + w - 1.0f, y_min, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_LIMIT), 1.0f);
    draw_line(x + 1.0f, y_max, x + w - 1.0f, y_max, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_LIMIT), 1.0f);
  }

  d2d_render_push_clip(rs, x + 1.0f, y + 1.0f, (w - 2.0f), (h - 2.0f));
  for (int i = 1; i < count; ++i) {
    int idx0 = (head - count + i - 1 + history_capacity) % history_capacity;
    int idx1 = (head - count + i + history_capacity) % history_capacity;
    double v0 = hist[idx0];
    double v1 = hist[idx1];
    double sy = (h - 2.0) / (max_v - min_v);
    float px0 = 0.0f;
    float py0 = y + h - 1.0f - (float)((v0 - min_v) * sy);
    float px1 = 0.0f;
    float py1 = y + h - 1.0f - (float)((v1 - min_v) * sy);
    if (hist_pos && machine_positions > 1) {
      int p0 = hist_pos[idx0];
      int p1 = hist_pos[idx1];
      if (p0 < 1) p0 = 1;
      if (p0 > machine_positions) p0 = machine_positions;
      if (p1 < 1) p1 = 1;
      if (p1 > machine_positions) p1 = machine_positions;
      px0 = x + 1.0f + (float)(p0 - 1) * ((w - 2.0f) / (float)(machine_positions - 1));
      px1 = x + 1.0f + (float)(p1 - 1) * ((w - 2.0f) / (float)(machine_positions - 1));
      if (p0 > p1 && (p0 - p1) > (machine_positions / 2)) {
        continue; // wrap-around: do not connect end-of-chart to beginning
      }
    } else {
      double sx = (count > 1) ? ((w - 2.0) / (double)(count - 1)) : (w - 2.0);
      px0 = x + 1.0f + (float)((i - 1) * sx);
      px1 = x + 1.0f + (float)(i * sx);
    }
    draw_line(px0, py0, px1, py1, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE), 1.0f);
  }
  d2d_render_pop_clip(rs);
}

static void draw_frame_values(float x, float y, float w, float h, const MeasurementResult* result, int count)
{
  d2d_render_draw_rect(rs, x, y, w, h, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);
  if (!result || count <= 0) return;

  wchar_t text[2048];
  text[0] = L'\0';
  size_t used = 0;
  int has_first = 0;
  int has_last = 0;
  int value_count = 0;
  for (int i = 0; i < count; ++i) {
    if (result->values[i][0].has) has_first = 1;
    if (result->values[i][1].has) has_last = 1;
  }
  value_count = has_last ? 2 : (has_first ? 1 : 0);
  for (int i = 0; i < count; ++i) {
    wchar_t token[64];
    const MeasurementValueSample* s0 = &result->values[i][0];
    const MeasurementValueSample* s1 = &result->values[i][1];
    if (value_count >= 2) {
      if (s0->has && s1->has) {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=%.2f|%.2f  ", i, s0->value, s1->value);
      } else if (s0->has) {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=%.2f|--  ", i, s0->value);
      } else if (s1->has) {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=--|%.2f  ", i, s1->value);
      } else {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=--|--  ", i);
      }
    } else if (value_count == 1) {
      if (s0->has) {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=%.2f  ", i, s0->value);
      } else if (s1->has) {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=%.2f  ", i, s1->value);
      } else {
        swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=--  ", i);
      }
    } else {
      swprintf_s(token, sizeof(token) / sizeof(wchar_t), L"F%d=--  ", i);
    }
    size_t len = wcslen(token);
    if (used + len + 1 >= (sizeof(text) / sizeof(wchar_t))) break;
    memcpy(text + used, token, len * sizeof(wchar_t));
    used += len;
    text[used] = L'\0';
  }
  d2d_render_draw_text_block(rs, x + 4.0f, y + 4.0f, w - 8.0f, h - 8.0f, text,
                             d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
}

static void paint_edit_mode(AppState* app, float width, float height, float col_w, float img_h)
{
  wchar_t buf_edit[256];
  float title_y = 8.0f;
  draw_text_line(10.0f, &title_y, L"Edit Mode", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));

  float g = 12.0f;
  float total_w = width - 4.0f * g;
  if (total_w < 300.0f) total_w = 300.0f;
  float center_w = total_w * 0.58f;
  float side_w = (total_w - center_w) * 0.5f;
  float panel_top = 32.0f;
  float panel_bottom = height - g;
  float left_x = g;
  float center_x = left_x + side_w + g;
  float right_x = center_x + center_w + g;

  d2d_render_draw_rect(rs, left_x, panel_top, side_w, panel_bottom - panel_top, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);
  d2d_render_draw_rect(rs, center_x, panel_top, center_w, panel_bottom - panel_top, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);
  d2d_render_draw_rect(rs, right_x, panel_top, side_w, panel_bottom - panel_top, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);

  int sup_sel = app->edit_supervisor_index;
  if (sup_sel < 0) sup_sel = 0;
  if (sup_sel >= g_cfg.config.num_supervisors) sup_sel = g_cfg.config.num_supervisors - 1;
  if (sup_sel < 0) sup_sel = 0;
  int cam_idx = (sup_sel < MAX_SUPERVISORS) ? app_resolve_supervisor_camera_index(app, sup_sel) : 0;
  if (cam_idx < 0 || cam_idx >= app->camera_count) cam_idx = 0;
  Image32u img = {0};
  int has_img = 0;
  int frame_count = 0;
  int edit_ctx = -1;
  int has_ctx = 0;
  int meas_count = 0;
  int ref_valid = 0;
  double ref_x = 0.0, ref_y = 0.0;
  int ref_lr_roi_valid = 0, ref_bottom_roi_valid = 0;
  RectU32 ref_lr_roi = {0};
  RectU32 ref_bottom_roi = {0};
  MeasurementRuntimeState meas_rt[MAX_MEASUREMENTS] = {};
  int meas_idx_local[MAX_MEASUREMENTS] = {0};
  EnterCriticalSection(&app->status_lock);
  if (cam_idx >= 0 && cam_idx < app->camera_count) {
    frame_count = app->cam_image[cam_idx].frame_count;
    if (frame_count > 0 && app->display_frame[cam_idx].data) {
      img = app->display_frame[cam_idx];
      has_img = 1;
    }
  }
  edit_ctx = sup_sel;
  if (edit_ctx >= 0) {
    has_ctx = app->sup_rt[edit_ctx].has_result;
    ref_valid = app->sup_rt[edit_ctx].ref.valid;
    ref_x = app->sup_rt[edit_ctx].ref.x;
    ref_y = app->sup_rt[edit_ctx].ref.y;
    ref_lr_roi_valid = app->sup_rt[edit_ctx].ref.lr_roi_valid;
    ref_lr_roi.x = app->sup_rt[edit_ctx].ref.lr_roi.x;
    ref_lr_roi.y = app->sup_rt[edit_ctx].ref.lr_roi.y;
    ref_lr_roi.w = app->sup_rt[edit_ctx].ref.lr_roi.w;
    ref_lr_roi.h = app->sup_rt[edit_ctx].ref.lr_roi.h;
    ref_bottom_roi_valid = app->sup_rt[edit_ctx].ref.bottom_roi_valid;
    ref_bottom_roi.x = app->sup_rt[edit_ctx].ref.bottom_roi.x;
    ref_bottom_roi.y = app->sup_rt[edit_ctx].ref.bottom_roi.y;
    ref_bottom_roi.w = app->sup_rt[edit_ctx].ref.bottom_roi.w;
    ref_bottom_roi.h = app->sup_rt[edit_ctx].ref.bottom_roi.h;
    meas_count = g_cfg.recipe.supervisors[edit_ctx].num_meas;
    meas_count = clamp_int(meas_count, 0, MAX_MEASUREMENTS);
  for (int m = 0; m < meas_count; ++m) {
      meas_rt[m] = app->sup_rt[edit_ctx].meas[m];
      meas_idx_local[m] = g_cfg.recipe.supervisors[edit_ctx].meas[m].idx;
    }
  }
  LeaveCriticalSection(&app->status_lock);

  float y_left = panel_top + 10.0f;
  wchar_t ctx_label[64];
  make_supervisor_label(sup_sel, ctx_label, sizeof(ctx_label) / sizeof(wchar_t));
  draw_text_line(left_x + 8.0f, &y_left, L"Measurements (All Frames)", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"Selected Supervisor: %s", ctx_label);
  draw_text_line(left_x + 8.0f, &y_left, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"Mapped Camera: %d", cam_idx + 1);
  draw_text_line(left_x + 8.0f, &y_left, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"Visual Frame Index: %d", app->visual_frame_index);
  draw_text_line(left_x + 8.0f, &y_left, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"Frames Available: %d", frame_count);
  draw_text_line(left_x + 8.0f, &y_left, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  if (!has_ctx || edit_ctx < 0) {
    draw_text_line(left_x + 8.0f, &y_left, L"No inspection results. Run Single Cycle.", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE));
  } else {
    for (int m = 0; m < meas_count; ++m) {
      int meas_idx = meas_idx_local[m];
      const wchar_t* name = (meas_idx >= 0 && meas_idx < g_cfg.recipe.num_measurements)
                              ? (g_cfg.recipe.meas[meas_idx].name[0] ? g_cfg.recipe.meas[meas_idx].name : g_cfg.recipe.meas[meas_idx].unique_id)
                              : L"Measurement";
      if (!name || name[0] == L'\0') name = L"Measurement";
      swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"%s: %.2f %s", name, meas_rt[m].result.output, measurement_result_label(meas_rt[m].result.pass));
      draw_text_line(left_x + 8.0f, &y_left, buf_edit, measurement_result_brush(meas_rt[m].result.pass));
      int fc = meas_rt[m].frame_count;
      fc = clamp_int(fc, 0, MAX_FRAMES);
      for (int f = 0; f < fc; f += 3) {
        wchar_t line[256];
        line[0] = L'\0';
        int upto = (f + 3 < fc) ? (f + 3) : fc;
        for (int k = f; k < upto; ++k) {
          wchar_t tok[64];
          const MeasurementValueSample* s0 = &meas_rt[m].result.values[k][0];
          const MeasurementValueSample* s1 = &meas_rt[m].result.values[k][1];
          if (s0->has && s1->has) {
            swprintf_s(tok, sizeof(tok) / sizeof(wchar_t), L"F%d=%.2f|%.2f  ", k, s0->value, s1->value);
          } else if (s0->has) {
            swprintf_s(tok, sizeof(tok) / sizeof(wchar_t), L"F%d=%.2f  ", k, s0->value);
          } else if (s1->has) {
            swprintf_s(tok, sizeof(tok) / sizeof(wchar_t), L"F%d=%.2f  ", k, s1->value);
          } else {
            swprintf_s(tok, sizeof(tok) / sizeof(wchar_t), L"F%d=--  ", k);
          }
          wcscat_s(line, sizeof(line) / sizeof(wchar_t), tok);
        }
        draw_text_line(left_x + 12.0f, &y_left, line, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
      }
    }
  }

  float y_center = panel_top + 10.0f;
  draw_text_line(center_x + 8.0f, &y_center, L"Image", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
  float img_x = center_x + 8.0f;
  float img_y = y_center + 4.0f;
  float img_w = center_w - 16.0f;
  float img_draw_h = panel_bottom - img_y - 8.0f;
  if (has_img) {
    draw_bgra_image(&img, img_x, img_y, img_w, img_draw_h);
    if (has_ctx && edit_ctx >= 0) {
      if (ref_lr_roi_valid) {
        RectI32 ref_lr = {(int32_t)ref_lr_roi.x, (int32_t)ref_lr_roi.y, (int32_t)ref_lr_roi.w, (int32_t)ref_lr_roi.h};
        draw_rect(img_x, img_y, img_w, img_draw_h, &ref_lr, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_ORANGE));
      }
      if (ref_bottom_roi_valid) {
        RectI32 ref_bottom = {(int32_t)ref_bottom_roi.x, (int32_t)ref_bottom_roi.y, (int32_t)ref_bottom_roi.w, (int32_t)ref_bottom_roi.h};
        draw_rect(img_x, img_y, img_w, img_draw_h, &ref_bottom, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_CYAN));
      }
      if (ref_valid) draw_reference_marker(img_x, img_y, img_w, img_draw_h, ref_x, ref_y, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));

      for (int m = 0; m < meas_count; ++m) {
        int meas_idx = meas_idx_local[m];
        if (meas_idx < 0 || meas_idx >= g_cfg.recipe.num_measurements) continue;
        int32_t roi_x = 0;
        int32_t roi_y = 0;
        int32_t roi_w = 0;
        int32_t roi_h = 0;
        int has_runtime_roi_for_edge_span = 0;
        uint32_t margin_left = g_cfg.config.supervisors[edit_ctx].margin.x;
        uint32_t margin_top = g_cfg.config.supervisors[edit_ctx].margin.y;
        uint32_t margin_right = g_cfg.config.supervisors[edit_ctx].margin.w;
        uint32_t margin_bottom = g_cfg.config.supervisors[edit_ctx].margin.h;
        if (meas_rt[m].roi_first.has || meas_rt[m].roi_last.has) {
          ID2D1Brush* roi_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE);
          if (meas_rt[m].roi_first.has) {
            RectI32 roi_first = {(int32_t)meas_rt[m].roi_first.value.x, (int32_t)meas_rt[m].roi_first.value.y,
                                 (int32_t)meas_rt[m].roi_first.value.w, (int32_t)meas_rt[m].roi_first.value.h};
            draw_rect(img_x, img_y, img_w, img_draw_h, &roi_first, img.width, img.height, roi_br);
            roi_x = roi_first.x;
            roi_y = roi_first.y;
            roi_w = roi_first.w;
            roi_h = roi_first.h;
            has_runtime_roi_for_edge_span = 1;
          }
          if (meas_rt[m].roi_last.has) {
            RectI32 roi_last = {(int32_t)meas_rt[m].roi_last.value.x, (int32_t)meas_rt[m].roi_last.value.y,
                                (int32_t)meas_rt[m].roi_last.value.w, (int32_t)meas_rt[m].roi_last.value.h};
            draw_rect(img_x, img_y, img_w, img_draw_h, &roi_last, img.width, img.height, roi_br);
            if (!has_runtime_roi_for_edge_span) {
              roi_x = roi_last.x;
              roi_y = roi_last.y;
              roi_w = roi_last.w;
              roi_h = roi_last.h;
              has_runtime_roi_for_edge_span = 1;
            }
          }
        } else if (meas_rt[m].roi.has) {
          roi_x = (int32_t)meas_rt[m].roi.value.x;
          roi_y = (int32_t)meas_rt[m].roi.value.y;
          roi_w = (int32_t)meas_rt[m].roi.value.w;
          roi_h = (int32_t)meas_rt[m].roi.value.h;
          has_runtime_roi_for_edge_span = 1;
        } else {
          roi_x = g_cfg.recipe.meas[meas_idx].p.roi.x;
          roi_y = g_cfg.recipe.meas[meas_idx].p.roi.y;
          roi_w = g_cfg.recipe.meas[meas_idx].p.roi.w;
          roi_h = g_cfg.recipe.meas[meas_idx].p.roi.h;
          if (roi_x == -1) roi_x = (int32_t)g_cfg.config.supervisors[edit_ctx].margin.x;
          else if (ref_valid) roi_x += (int32_t)lround(ref_x);
          if (roi_y == -1) roi_y = (int32_t)g_cfg.config.supervisors[edit_ctx].margin.y;
          else if (ref_valid) roi_y += (int32_t)lround(ref_y);
          if (roi_w == -1) {
            int64_t eff_w = (int64_t)img.width - (int64_t)margin_left - (int64_t)margin_right;
            if (eff_w < 0) eff_w = 0;
            if (eff_w > INT32_MAX) eff_w = INT32_MAX;
            roi_w = (int32_t)eff_w;
          }
          if (roi_h == -1) {
            int64_t eff_h = (int64_t)img.height - (int64_t)margin_top - (int64_t)margin_bottom;
            if (eff_h < 0) eff_h = 0;
            if (eff_h > INT32_MAX) eff_h = INT32_MAX;
            roi_h = (int32_t)eff_h;
          }
        }
        if (!has_runtime_roi_for_edge_span) {
          ID2D1Brush* roi_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE);
          RectI32 roi = {roi_x, roi_y, roi_w, roi_h};
          draw_rect(img_x, img_y, img_w, img_draw_h, &roi, img.width, img.height, roi_br);
        }
        if (meas_rt[m].edge_left.has && meas_rt[m].edge_right.has) {
          draw_edge_line(img_x, img_y, img_w, img_draw_h, meas_rt[m].edge_left.value, roi_y, roi_h, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_ORANGE));
          draw_edge_line(img_x, img_y, img_w, img_draw_h, meas_rt[m].edge_right.value, roi_y, roi_h, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_ORANGE));
        }
      }
    }
  } else {
    d2d_render_draw_rect(rs, img_x, img_y, img_w, img_draw_h, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);
    float y_msg = img_y + 10.0f;
    draw_text_line(img_x + 8.0f, &y_msg, L"No image to display", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    draw_text_line(img_x + 8.0f, &y_msg, L"Use Batch->Single Cycle (Edit)", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  }

  float y_right = panel_top + 10.0f;
  draw_text_line(right_x + 8.0f, &y_right, L"Right Info", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"Camera Backend: %s", (g_cfg.config.camera_backend == 1) ? L"Sapera" : L"Sim");
  draw_text_line(right_x + 8.0f, &y_right, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"PLC Backend: %s", (g_cfg.config.plc_backend == 1) ? L"Hilscher" : L"Sim");
  draw_text_line(right_x + 8.0f, &y_right, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  swprintf_s(buf_edit, sizeof(buf_edit) / sizeof(wchar_t), L"Frame Size: %ux%u",
             g_cfg.config.cameras[cam_idx].width, g_cfg.config.cameras[cam_idx].height);
  draw_text_line(right_x + 8.0f, &y_right, buf_edit, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  draw_text_line(right_x + 8.0f, &y_right, L"Reserved for recipe/edit info", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE));
}

static void paint_inspection_mode(AppState* app, float width, float height, float col_w, float img_h)
{
  const AppCycleSnapshot* snapshot = app_cycle_snapshot_get(app);
  int displayed_ctx[3] = {0};
  int display_start = 0;
  int display_count = 0;
  int selected_ctx = 0;
  int procedure_ctx = -1;
  InspectionExecMode procedure_mode = INSPECTION_EXEC_NORMAL;
  EnterCriticalSection(&app->status_lock);
  display_start = app->inspection_display_start;
  selected_ctx = app->selected_supervisor_index;
  procedure_ctx = app->exec_mode_supervisor_index;
  procedure_mode = app->exec_mode;
  LeaveCriticalSection(&app->status_lock);
  display_count = app_get_inspection_display_contexts(app, display_start, displayed_ctx, 3, NULL);
  {
    int selected_visible = 0;
    for (int i = 0; i < display_count; ++i) {
      if (displayed_ctx[i] == selected_ctx) {
        selected_visible = 1;
        break;
      }
    }
    if (!selected_visible) selected_ctx = -1;
  }
  
  wchar_t buf[256];
  for (int col = 0; col < display_count; ++col) {
    int ctx = displayed_ctx[col];
    int cam_idx = app_resolve_supervisor_camera_index(app, ctx);
    wchar_t ctx_label[64];
    make_supervisor_label(ctx, ctx_label, sizeof(ctx_label) / sizeof(wchar_t));
    float x = col * col_w + 10.0f;
    float y = 8.0f;
    int highlighted = ((procedure_mode == INSPECTION_EXEC_CALIBRATION || procedure_mode == INSPECTION_EXEC_VERIFICATION) &&
                       (ctx == procedure_ctx));
    int selected_highlight = (ctx == selected_ctx);
    {
      d2d_render_draw_rect(rs, col * col_w + 4.0f, 4.0f, col_w - 8.0f, height - 8.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG), 1.0f);
    }
  
    if (selected_highlight) {
      d2d_render_draw_rect(rs, col * col_w + 6.0f, 6.0f, col_w - 12.0f, height - 12.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_CYAN), 1.5f);
    }
    if (highlighted) {
      d2d_render_draw_rect(rs, col * col_w + 4.0f, 4.0f, col_w - 8.0f, height - 8.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD), 2.0f);
    }
  
    if (ctx == selected_ctx) swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s (Cam %d) [Selected]", ctx_label, cam_idx + 1);
    else swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s (Cam %d)", ctx_label, cam_idx + 1);
    draw_text_line(x, &y, buf, highlighted ? d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD) : d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  
    Image32u img = {0};
    int has_img = 0;
    int has_ctx = 0;
    double acq_ms = 0.0;
    double insp_ms = 0.0;
    int ctx_pos = 0;
    int meas_count = 0;
    int ref_valid = 0;
    double ref_x = 0.0, ref_y = 0.0;
    int ref_lr_roi_valid = 0, ref_bottom_roi_valid = 0;
    RectU32 ref_lr_roi = {0};
    RectU32 ref_bottom_roi = {0};
  
    EnterCriticalSection(&app->status_lock);
    if (cam_idx >= 0 && cam_idx < app->camera_count && app->cam_image[cam_idx].frame_count > 0 && app->display_frame[cam_idx].data) {
      img = app->display_frame[cam_idx];
      has_img = 1;
    }
    if (ctx < MAX_SUPERVISORS) {
      has_ctx = app->sup_rt[ctx].has_result;
      insp_ms = app->sup_rt[ctx].inspect_ms;
      ctx_pos = app->sup_rt[ctx].position_1based;
      ref_valid = app->sup_rt[ctx].ref.valid;
      ref_x = app->sup_rt[ctx].ref.x;
      ref_y = app->sup_rt[ctx].ref.y;
      ref_lr_roi_valid = app->sup_rt[ctx].ref.lr_roi_valid;
      ref_lr_roi.x = app->sup_rt[ctx].ref.lr_roi.x;
      ref_lr_roi.y = app->sup_rt[ctx].ref.lr_roi.y;
      ref_lr_roi.w = app->sup_rt[ctx].ref.lr_roi.w;
      ref_lr_roi.h = app->sup_rt[ctx].ref.lr_roi.h;
      ref_bottom_roi_valid = app->sup_rt[ctx].ref.bottom_roi_valid;
      ref_bottom_roi.x = app->sup_rt[ctx].ref.bottom_roi.x;
      ref_bottom_roi.y = app->sup_rt[ctx].ref.bottom_roi.y;
      ref_bottom_roi.w = app->sup_rt[ctx].ref.bottom_roi.w;
      ref_bottom_roi.h = app->sup_rt[ctx].ref.bottom_roi.h;
      meas_count = g_cfg.recipe.supervisors[ctx].num_meas;
      meas_count = clamp_int(meas_count, 0, MAX_MEASUREMENTS);
    }
    if (cam_idx >= 0 && cam_idx < app->camera_count) acq_ms = app->cam_image[cam_idx].last_acq_ms;
  
    if (has_img) {
      float img_x = col * col_w + 10.0f;
      float img_y = y + 4.f;
      float draw_w = col_w - 20.0f;
      float draw_h = img_h - 50.0f;
      draw_bgra_image(&img, img_x, img_y, draw_w, draw_h);
      if (ref_lr_roi_valid) {
        RectI32 ref_lr = {(int32_t)ref_lr_roi.x, (int32_t)ref_lr_roi.y, (int32_t)ref_lr_roi.w, (int32_t)ref_lr_roi.h};
        draw_rect(img_x, img_y, draw_w, draw_h, &ref_lr, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_ORANGE));
      }
      if (ref_bottom_roi_valid) {
        RectI32 ref_bottom = {(int32_t)ref_bottom_roi.x, (int32_t)ref_bottom_roi.y, (int32_t)ref_bottom_roi.w, (int32_t)ref_bottom_roi.h};
        draw_rect(img_x, img_y, draw_w, draw_h, &ref_bottom, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_CYAN));
      }
      if (ref_valid) draw_reference_marker(img_x, img_y, draw_w, draw_h, ref_x, ref_y, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
  
      for (int m = 0; m < meas_count; ++m) {
        int meas_idx = g_cfg.recipe.supervisors[ctx].meas[m].idx;
        if (meas_idx < 0 || meas_idx >= g_cfg.recipe.num_measurements) continue;
        int32_t roi_x = 0;
        int32_t roi_y = 0;
        int32_t roi_w = 0;
        int32_t roi_h = 0;
        int has_runtime_roi_for_edge_span = 0;
        uint32_t margin_left = g_cfg.config.supervisors[ctx].margin.x;
        uint32_t margin_top = g_cfg.config.supervisors[ctx].margin.y;
        uint32_t margin_right = g_cfg.config.supervisors[ctx].margin.w;
        uint32_t margin_bottom = g_cfg.config.supervisors[ctx].margin.h;
        if (app->sup_rt[ctx].meas[m].roi_first.has || app->sup_rt[ctx].meas[m].roi_last.has) {
          ID2D1Brush* roi_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE);
          if (app->sup_rt[ctx].meas[m].roi_first.has) {
            RectI32 roi_first = {(int32_t)app->sup_rt[ctx].meas[m].roi_first.value.x, (int32_t)app->sup_rt[ctx].meas[m].roi_first.value.y,
                                 (int32_t)app->sup_rt[ctx].meas[m].roi_first.value.w, (int32_t)app->sup_rt[ctx].meas[m].roi_first.value.h};
            draw_rect(img_x, img_y, draw_w, draw_h, &roi_first, img.width, img.height, roi_br);
            roi_x = roi_first.x;
            roi_y = roi_first.y;
            roi_w = roi_first.w;
            roi_h = roi_first.h;
            has_runtime_roi_for_edge_span = 1;
          }
          if (app->sup_rt[ctx].meas[m].roi_last.has) {
            RectI32 roi_last = {(int32_t)app->sup_rt[ctx].meas[m].roi_last.value.x, (int32_t)app->sup_rt[ctx].meas[m].roi_last.value.y,
                                (int32_t)app->sup_rt[ctx].meas[m].roi_last.value.w, (int32_t)app->sup_rt[ctx].meas[m].roi_last.value.h};
            draw_rect(img_x, img_y, draw_w, draw_h, &roi_last, img.width, img.height, roi_br);
            if (!has_runtime_roi_for_edge_span) {
              roi_x = roi_last.x;
              roi_y = roi_last.y;
              roi_w = roi_last.w;
              roi_h = roi_last.h;
              has_runtime_roi_for_edge_span = 1;
            }
          }
        } else if (app->sup_rt[ctx].meas[m].roi.has) {
          roi_x = (int32_t)app->sup_rt[ctx].meas[m].roi.value.x;
          roi_y = (int32_t)app->sup_rt[ctx].meas[m].roi.value.y;
          roi_w = (int32_t)app->sup_rt[ctx].meas[m].roi.value.w;
          roi_h = (int32_t)app->sup_rt[ctx].meas[m].roi.value.h;
          has_runtime_roi_for_edge_span = 1;
        } else {
          roi_x = g_cfg.recipe.meas[meas_idx].p.roi.x;
          roi_y = g_cfg.recipe.meas[meas_idx].p.roi.y;
          roi_w = g_cfg.recipe.meas[meas_idx].p.roi.w;
          roi_h = g_cfg.recipe.meas[meas_idx].p.roi.h;
          if (roi_x == -1) roi_x = (int32_t)g_cfg.config.supervisors[ctx].margin.x;
          else if (ref_valid) roi_x += (int32_t)lround(ref_x);
          if (roi_y == -1) roi_y = (int32_t)g_cfg.config.supervisors[ctx].margin.y;
          else if (ref_valid) roi_y += (int32_t)lround(ref_y);
          if (roi_w == -1) {
            int64_t eff_w = (int64_t)img.width - (int64_t)margin_left - (int64_t)margin_right;
            if (eff_w < 0) eff_w = 0;
            if (eff_w > INT32_MAX) eff_w = INT32_MAX;
            roi_w = (int32_t)eff_w;
          }
          if (roi_h == -1) {
            int64_t eff_h = (int64_t)img.height - (int64_t)margin_top - (int64_t)margin_bottom;
            if (eff_h < 0) eff_h = 0;
            if (eff_h > INT32_MAX) eff_h = INT32_MAX;
            roi_h = (int32_t)eff_h;
          }
        }
        if (!has_runtime_roi_for_edge_span) {
          ID2D1Brush* roi_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BLUE);
          RectI32 roi = {roi_x, roi_y, roi_w, roi_h};
          draw_rect(img_x, img_y, draw_w, draw_h, &roi, img.width, img.height, roi_br);
        }

        if (has_ctx && app->sup_rt[ctx].meas[m].edge_left.has && app->sup_rt[ctx].meas[m].edge_right.has) {
          draw_edge_line(img_x, img_y, draw_w, draw_h, app->sup_rt[ctx].meas[m].edge_left.value, roi_y, roi_h, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_ORANGE));
          draw_edge_line(img_x, img_y, draw_w, draw_h, app->sup_rt[ctx].meas[m].edge_right.value, roi_y, roi_h, img.width, img.height, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_ORANGE));
        }
      }
      y += (img_h - 40.0f);
    } else {
      draw_text_line(x, &y, L"No frame", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
      y += (img_h - 40.0f);
    }
    LeaveCriticalSection(&app->status_lock);
  
    if (has_ctx) {
      swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Pos: %d  Acq (ms): %.2f  Inspect (ms): %.2f", ctx_pos, acq_ms, insp_ms);
      draw_text_line(x, &y, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    } else {
      draw_text_line(x, &y, L"No result yet", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    }
  
    float chart_w = col_w - 20.0f;
    float chart_h = 70.0f;
    float chart_x = col * col_w + 10.0f;
    float chart_y = y + 4.0f;
  
    for (int m = 0; m < meas_count; ++m) {
      int meas_idx = g_cfg.recipe.supervisors[ctx].meas[m].idx;
      if (meas_idx < 0 || meas_idx >= g_cfg.recipe.num_measurements) continue;
      double hist[CHART_SAMPLES] = {0};
      int hist_pos[CHART_SAMPLES] = {0};
      int head = 0, count = 0;
      int frame_count = 0;
      double val = 0.0;
      MeasurementResultClass pass_class = MEAS_RESULT_FAIL;
      int cur_pos = 0;
      MeasurementResult frame_result = {0};
      wchar_t mt[32] = L"mean_distance";
      EnterCriticalSection(&app->status_lock);
      head = app->sup_rt[ctx].meas[m].hist_head;
      count = app->sup_rt[ctx].meas[m].hist_count;
      memcpy(hist, app->sup_rt[ctx].meas[m].hist, sizeof(hist));
      memcpy(hist_pos, app->sup_rt[ctx].meas[m].hist_pos, sizeof(hist_pos));
      frame_count = app->sup_rt[ctx].meas[m].frame_count;
      if (frame_count > MAX_FRAMES) frame_count = MAX_FRAMES;
      frame_result = app->sup_rt[ctx].meas[m].result;
      _snwprintf_s(mt, sizeof(mt) / sizeof(mt[0]), _TRUNCATE, L"%s", app->sup_rt[ctx].meas[m].algo_id);
      val = app->sup_rt[ctx].meas[m].result.output;
      pass_class = app->sup_rt[ctx].meas[m].result.pass;
      cur_pos = app->sup_rt[ctx].position_1based;
      if (cur_pos <= 0) {
        int off = (ctx >= 0 && ctx < MAX_SUPERVISORS) ? g_cfg.config.supervisors[ctx].position_offset : 0;
        cur_pos = resolve_position_1based_from_base_and_offset(app->machine_position,
                                                               off,
                                                               g_cfg.config.machine_positions);
      }
      LeaveCriticalSection(&app->status_lock);
  
      if (app->chart_view_mode == CHART_VIEW_FRAMES) draw_frame_values(chart_x, chart_y, chart_w, chart_h, &frame_result, frame_count);
      else draw_chart(chart_x, chart_y, chart_w, chart_h, hist, hist_pos, head, count,
                      clamp_int(g_cfg.config.machine_positions, 1, CHART_SAMPLES),
                      g_cfg.recipe.meas[meas_idx].p.min, g_cfg.recipe.meas[meas_idx].p.max,
                      g_cfg.config.machine_positions, cur_pos);
      chart_y += chart_h + 2.0f;
  
      if (has_ctx) {
        const wchar_t* name = g_cfg.recipe.meas[meas_idx].name[0] ? g_cfg.recipe.meas[meas_idx].name : g_cfg.recipe.meas[meas_idx].unique_id;
        if (!name || name[0] == L'\0') {
          name = fallback_algo_name(mt);
        }
        if (app->chart_view_mode == CHART_VIEW_FRAMES) swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s: %.2f  %s  (frames=%d)", name, val, measurement_result_label(pass_class), frame_count);
        else swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s: %.2f  %s", name, val, measurement_result_label(pass_class));
      } else {
        swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Measurement: --");
      }
      draw_text_line(chart_x, &chart_y, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    }

    {
      int gauge_count = clamp_int(g_cfg.recipe.num_gauges, 0, MAX_GAUGES);
      int printed_header = 0;
      for (int g = 0; g < gauge_count; ++g) {
        if (!g_cfg.recipe.gauges[g].enabled) continue;

        double hist[CHART_SAMPLES] = {0};
        int hist_pos[CHART_SAMPLES] = {0};
        int head = 0;
        int count = 0;
        int has_limits = 0;
        double lsl = 0.0;
        double usl = 0.0;
        int has_value = 0;
        double value = 0.0;
        int quality_class = GAUGE_QUALITY_UNKNOWN;
        int cur_pos = 0;
        const wchar_t* gauge_name = g_cfg.recipe.gauges[g].name[0] ? g_cfg.recipe.gauges[g].name : NULL;
        if (!gauge_name || gauge_name[0] == L'\0') gauge_name = L"Gauge";

        if (snapshot && ctx >= 0 && ctx < MAX_SUPERVISORS && g >= 0 && g < MAX_GAUGES) {
          head = snapshot->gauges[g].hist_head[ctx];
          count = snapshot->gauges[g].hist_count[ctx];
          memcpy(hist, snapshot->gauges[g].hist[ctx], sizeof(hist));
          memcpy(hist_pos, snapshot->gauges[g].hist_pos[ctx], sizeof(hist_pos));
          has_limits = snapshot->gauges[g].has_lsl_usl;
          lsl = snapshot->gauges[g].lsl;
          usl = snapshot->gauges[g].usl;
          has_value = snapshot->gauges[g].has_value[ctx];
          value = snapshot->gauges[g].value[ctx];
          quality_class = snapshot->gauges[g].quality_class[ctx];
          cur_pos = snapshot->supervisors[ctx].position_1based;
        }

        if (!printed_header) {
          draw_text_line(chart_x, &chart_y, L"Gauges", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
          printed_header = 1;
        }

        draw_chart(chart_x, chart_y, chart_w, chart_h, hist, hist_pos, head, count,
                   clamp_int(g_cfg.config.machine_positions, 1, CHART_SAMPLES),
                   has_limits ? lsl : 0.0, has_limits ? usl : 0.0,
                   g_cfg.config.machine_positions, cur_pos);
        chart_y += chart_h + 2.0f;

        if (has_value) {
          swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s: %.2f mm  %s", gauge_name, value, gauge_quality_label(quality_class));
        } else {
          swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s: --", gauge_name);
        }
        ID2D1Brush* q_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG);
        if (quality_class == GAUGE_QUALITY_IN_RANGE) q_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_PASS);
        else if (quality_class == GAUGE_QUALITY_LOW || quality_class == GAUGE_QUALITY_HIGH) q_br = d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FAIL);
        draw_text_line(chart_x, &chart_y, buf, q_br);
      }
    }
  }

  float gx = 3.0f * col_w + 10.0f;
  float gy = 28.0f;
  float panel_w = col_w - 20.0f;
  draw_text_line(gx, &gy, L"Production", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  draw_text_line(gx, &gy, app->running ? L"Status: RUNNING" : L"Status: STOPPED", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  
  uint64_t cycles = 0, pass = 0, fail = 0, bcycles = 0, bpass = 0, bfail = 0;
  uint64_t batch_ctx_pass[MAX_SUPERVISORS] = {0};
  uint64_t batch_ctx_fail[MAX_SUPERVISORS] = {0};
  uint64_t scycles = 0, spass = 0, sfail = 0;
  uint64_t shift_ctx_cycles[MAX_SUPERVISORS] = {0};
  uint64_t shift_ctx_pass[MAX_SUPERVISORS] = {0};
  uint64_t shift_ctx_fail[MAX_SUPERVISORS] = {0};
  double part_ms = 0.0;
  double acq_ms = 0.0;
  double acq_fps = 0.0;
  double cam_rpm = 0.0;
  double insp_ms = 0.0;
  double cycle_ms = 0.0;
  double cycle_avg_ms = 0.0;
  int batch_open = 0, batch_suspended = 0;
  wchar_t batch_code[64] = {0};
  wchar_t recipe_code[64] = {0};
  int shift_current = 0;
  int shift_suspended = 0;
  int machine_position = 0;
  InspectionExecMode exec_mode = INSPECTION_EXEC_NORMAL;
  int exec_mode_cycles_left = 0;
  int exec_mode_supervisor_index = -1;
  int verification_collect_highlight = 0;
  if (snapshot) {
    cycles = snapshot->total_cycles;
    pass = snapshot->total_pass;
    fail = snapshot->total_fail;
    bcycles = snapshot->batch_cycles;
    bpass = snapshot->batch_pass;
    bfail = snapshot->batch_fail;
    for (int c = 0; c < MAX_SUPERVISORS; ++c) {
      batch_ctx_pass[c] = snapshot->batch_ctx_pass[c];
      batch_ctx_fail[c] = snapshot->batch_ctx_fail[c];
    }
    scycles = snapshot->shift_cycles;
    spass = snapshot->shift_pass;
    sfail = snapshot->shift_fail;
    for (int c = 0; c < MAX_SUPERVISORS; ++c) {
      shift_ctx_cycles[c] = snapshot->shift_ctx_cycles[c];
      shift_ctx_pass[c] = snapshot->shift_ctx_pass[c];
      shift_ctx_fail[c] = snapshot->shift_ctx_fail[c];
    }
    shift_current = snapshot->shift_current;
    shift_suspended = snapshot->shift_suspended;
    exec_mode = (InspectionExecMode)snapshot->exec_mode;
    exec_mode_cycles_left = snapshot->exec_mode_cycles_left;
    exec_mode_supervisor_index = snapshot->exec_mode_supervisor_index;
    verification_collect_highlight = snapshot->verification_collect_highlight;
    part_ms = snapshot->last_part_interval_ms;
    cycle_ms = snapshot->last_cycle_elapsed_ms;
    cycle_avg_ms = snapshot->avg_cycle_elapsed_ms;
    machine_position = snapshot->machine_position;
    batch_open = snapshot->batch_open;
    batch_suspended = snapshot->batch_suspended;
    acq_ms = snapshot->avg_acq_ms;
    acq_fps = snapshot->avg_acq_fps;
    cam_rpm = snapshot->avg_cam_rpm;
    insp_ms = snapshot->avg_insp_ms;
    _snwprintf_s(batch_code, sizeof(batch_code) / sizeof(wchar_t), _TRUNCATE, L"%s", snapshot->batch_code);
    _snwprintf_s(recipe_code, sizeof(recipe_code) / sizeof(wchar_t), _TRUNCATE, L"%s", snapshot->recipe_code);
  }
  EnterCriticalSection(&app->status_lock);
  selected_ctx = app->selected_supervisor_index;
  LeaveCriticalSection(&app->status_lock);
  
  {
    float panel_y0 = gy;
    wchar_t exec_ctx_label[64] = L"";
    if (exec_mode_supervisor_index >= 0 && exec_mode_supervisor_index < MAX_SUPERVISORS) {
      make_supervisor_label(exec_mode_supervisor_index, exec_ctx_label, sizeof(exec_ctx_label) / sizeof(wchar_t));
    }
    if (exec_mode == INSPECTION_EXEC_CALIBRATION) {
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Execution Mode: CALIBRATION (%d cycles left, %s)",
               exec_mode_cycles_left, exec_ctx_label);
    draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    } else if (exec_mode == INSPECTION_EXEC_VERIFICATION) {
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Execution Mode: VERIFICATION (%d cycles left, %s)",
               exec_mode_cycles_left, exec_ctx_label);
    draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    } else draw_text_line(gx, &gy, L"Execution Mode: NORMAL", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    if (exec_mode == INSPECTION_EXEC_VERIFICATION && verification_collect_highlight) {
      draw_text_line(gx, &gy, L"Verification: CYCLE 4 SAMPLE COLLECTED", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    }
    if (selected_ctx >= 0) {
      wchar_t selected_ctx_label[64];
      make_supervisor_label(selected_ctx, selected_ctx_label, sizeof(selected_ctx_label) / sizeof(wchar_t));
      swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Selected Supervisor: %s", selected_ctx_label);
    } else swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Selected Supervisor: NONE");
    draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    draw_rounded_panel(gx - 6.0f, panel_y0 - 46.0f, panel_w + 12.0f, (gy - panel_y0 + 40.f) + 10.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  }
  
  gy += 20.f;

  {
    float panel_y0 = gy;
    draw_text_line(gx, &gy, L"Timing", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Visual Frame Index: %d", app->visual_frame_index); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Part Interval (ms): %.2f", part_ms); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    // swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Machine Position: %d / %d", machine_position, (g_cfg.config.machine_positions > 0) ? g_cfg.config.machine_positions : 36); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Acquisition (ms): %.2f", acq_ms); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Acquisition FPS: %.2f", acq_fps); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Camera RPM: %.2f", cam_rpm); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Inspection (ms): %.2f", insp_ms); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Rendering (ms): %.2f", g_last_render_ms); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Cycle (ms): %.2f", cycle_ms); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Cycle Avg (ms): %.2f", cycle_avg_ms); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    draw_rounded_panel(gx - 6.0f, panel_y0 - 6.0f, panel_w + 12.0f, (gy - panel_y0) + 10.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  }
  gy += 20.f;
  
  {
    float panel_y0 = gy;
    draw_text_line(gx, &gy, L"Production Totals", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Cycles: %llu", (unsigned long long)cycles); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Pass: %llu", (unsigned long long)pass); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_PASS));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Fail: %llu", (unsigned long long)fail); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FAIL));
    draw_rounded_panel(gx - 6.0f, panel_y0 - 6.0f, panel_w + 12.0f, (gy - panel_y0) + 10.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  }
  gy += 20.f;
  
  {
    float panel_y0 = gy;
    draw_text_line(gx, &gy, L"Batch Counters", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    if (!batch_open) draw_text_line(gx, &gy, L"State: CLOSED", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    else if (batch_suspended) draw_text_line(gx, &gy, L"State: SUSPENDED", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    else draw_text_line(gx, &gy, L"State: OPEN", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Batch Code: %s", batch_code[0] ? batch_code : L"-"); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Recipe Code: %s", recipe_code[0] ? recipe_code : L"-"); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Cycles: %llu", (unsigned long long)bcycles); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Pass: %llu", (unsigned long long)bpass); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_PASS));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Fail: %llu", (unsigned long long)bfail); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FAIL));
    {
      int sup_count_batch = clamp_int(g_cfg.config.num_supervisors, 0, MAX_SUPERVISORS);
      for (int c = 0; c < sup_count_batch; ++c) {
        wchar_t batch_ctx_label[64];
        make_supervisor_label(c, batch_ctx_label, sizeof(batch_ctx_label) / sizeof(wchar_t));
        swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s: P=%llu F=%llu", batch_ctx_label,
                   (unsigned long long)batch_ctx_pass[c], (unsigned long long)batch_ctx_fail[c]);
        draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
      }
    }
    draw_rounded_panel(gx - 6.0f, panel_y0 - 6.0f, panel_w + 12.0f, (gy - panel_y0) + 10.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  }
  gy += 20.f;
  
  {
    float panel_y0 = gy;
    draw_text_line(gx, &gy, L"Shift Counters", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Current Shift: %d", shift_current); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    draw_text_line(gx, &gy, shift_suspended ? L"State: SUSPENDED" : L"State: ACTIVE", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Cycles: %llu", (unsigned long long)scycles); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Pass: %llu", (unsigned long long)spass); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_PASS));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Fail: %llu", (unsigned long long)sfail); draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FAIL));
    int active_sup = g_cfg.config.num_supervisors;
    active_sup = clamp_int(active_sup, 1, 3);
    for (int c = 0; c < active_sup; ++c) {
      swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Ctx%d: C=%llu P=%llu F=%llu", c + 1,
                 (unsigned long long)shift_ctx_cycles[c],
                 (unsigned long long)shift_ctx_pass[c],
                 (unsigned long long)shift_ctx_fail[c]);
      draw_text_line(gx, &gy, buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    }
    draw_rounded_panel(gx - 6.0f, panel_y0 - 6.0f, panel_w + 12.0f, (gy - panel_y0) + 10.0f, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
  }
  
  int popup_visible = 0;
  int popup_ctx = -1;
  int popup_meas_count = 0;
  int popup_pass = 0;
  MeasurementRuntimeState popup_meas[MAX_MEASUREMENTS] = {};
  EnterCriticalSection(&app->status_lock);
  popup_visible = app->verification.popup_visible;
  popup_ctx = app->verification.popup_supervisor_index;
  popup_meas_count = app->verification.popup_meas_count;
  popup_pass = app->verification.popup_pass;
  popup_meas_count = clamp_int(popup_meas_count, 0, MAX_MEASUREMENTS);
  for (int m = 0; m < popup_meas_count; ++m) popup_meas[m] = app->verification.popup_meas[m];
  LeaveCriticalSection(&app->status_lock);
  
  if (popup_visible) {
    float box_w = width * 0.58f;
    float box_h = height * 0.56f;
    if (box_w < 620.0f) box_w = 620.0f;
    if (box_h < 360.0f) box_h = 360.0f;
    float bx = (width - box_w) * 0.5f;
    float by = (height - box_h) * 0.5f;
    d2d_render_fill_rect(rs, bx, by, box_w, box_h, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_BG));
    d2d_render_draw_rect(rs, bx, by, box_w, box_h, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD), 2.0f);
  
    float ty = by + 12.0f;
    wchar_t popup_ctx_label[64];
    make_supervisor_label(popup_ctx, popup_ctx_label, sizeof(popup_ctx_label) / sizeof(wchar_t));
    draw_text_line(bx + 16.0f, &ty, L"Verification Results (Collected at Cycle 4)", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_GOLD));
    swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Supervisor: %s    Result: %s", popup_ctx_label, popup_pass ? L"PASS" : L"FAIL");
    draw_text_line(bx + 16.0f, &ty, buf, popup_pass ? d2d_render_get_brush(rs, D2D_RENDER_BRUSH_PASS) : d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FAIL));
    draw_text_line(bx + 16.0f, &ty, L"Press ESC to close", d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
    ty += 6.0f;
  
    for (int m = 0; m < popup_meas_count; ++m) {
      int meas_idx = -1;
      if (popup_ctx >= 0 && popup_ctx < MAX_SUPERVISORS) meas_idx = g_cfg.recipe.supervisors[popup_ctx].meas[m].idx;
      if (meas_idx >= 0 && meas_idx < g_cfg.recipe.num_measurements &&
          (g_cfg.recipe.meas[meas_idx].name[0] || g_cfg.recipe.meas[meas_idx].unique_id[0])) {
        const wchar_t* meas_name = g_cfg.recipe.meas[meas_idx].name[0] ? g_cfg.recipe.meas[meas_idx].name : g_cfg.recipe.meas[meas_idx].unique_id;
        swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"%s: %.3f  %s", meas_name,
                   popup_meas[m].result.output, measurement_result_label(popup_meas[m].result.pass));
      } else {
        swprintf_s(buf, sizeof(buf) / sizeof(wchar_t), L"Measurement %d: %.3f  %s", m + 1,
                   popup_meas[m].result.output, measurement_result_label(popup_meas[m].result.pass));
      }
      draw_text_line(bx + 16.0f, &ty, buf, measurement_result_brush(popup_meas[m].result.pass));
      {
        wchar_t frames_buf[1024];
        size_t used = 0;
        int fcount = popup_meas[m].frame_count;
        fcount = clamp_int(fcount, 0, MAX_FRAMES);
        used += (size_t)swprintf_s(frames_buf + used, (sizeof(frames_buf) / sizeof(wchar_t)) - used, L"  Frames: ");
        for (int f = 0; f < fcount; ++f) {
          const MeasurementValueSample* s0 = &popup_meas[m].result.values[f][0];
          const MeasurementValueSample* s1 = &popup_meas[m].result.values[f][1];
          int n = 0;
          if (s0->has && s1->has) {
            n = swprintf_s(frames_buf + used, (sizeof(frames_buf) / sizeof(wchar_t)) - used,
                           L"F%d=%.3f|%.3f ", f, s0->value, s1->value);
          } else if (s0->has) {
            n = swprintf_s(frames_buf + used, (sizeof(frames_buf) / sizeof(wchar_t)) - used,
                           L"F%d=%.3f ", f, s0->value);
          } else if (s1->has) {
            n = swprintf_s(frames_buf + used, (sizeof(frames_buf) / sizeof(wchar_t)) - used,
                           L"F%d=%.3f ", f, s1->value);
          } else {
            n = swprintf_s(frames_buf + used, (sizeof(frames_buf) / sizeof(wchar_t)) - used,
                           L"F%d=-- ", f);
          }
          if (n <= 0) break;
          used += (size_t)n;
          if (used + 32 >= (sizeof(frames_buf) / sizeof(wchar_t))) break;
        }
        draw_text_line(bx + 16.0f, &ty, frames_buf, d2d_render_get_brush(rs, D2D_RENDER_BRUSH_FG));
      }
      if (ty > (by + box_h - 24.0f)) break;
    }
  }
}

void app_on_paint(AppState* app, HDC hdc)
{
  (void)hdc;
  if (!app) return;
  rs = render_state_from_app(app);
  if (!rs) return;
  LARGE_INTEGER t0, t1, tf;
  QueryPerformanceCounter(&t0);
  QueryPerformanceFrequency(&tf);

  if (!d2d_render_begin_frame(rs, 0.08f, 0.09f, 0.11f, 1.0f)) return;

  float width = 0.0f;
  float height = 0.0f;
  d2d_render_get_size(rs, &width, &height);
  float col_w = width / 4.0f;
  float img_h = height * 0.55f;

  if (app->work_mode == APP_MODE_EDIT) {
    paint_edit_mode(app, width, height, col_w, img_h);
  } else {
    paint_inspection_mode(app, width, height, col_w, img_h);
  }

  HRESULT hr = d2d_render_end_frame(rs);
  QueryPerformanceCounter(&t1);
  g_last_render_ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)tf.QuadPart;
  (void)hr;
}











