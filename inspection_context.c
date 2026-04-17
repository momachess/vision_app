#include "inspection_context.h"
#include "algos.h"
#include "algo_registry.h"
#include "log.h"
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHART_SAMPLES MAX_HIST_COUNT
#define MEAS_RESULT_FAIL_OUTPUT_VALUE 0.0

static double qpc_ms_since(LARGE_INTEGER start, LARGE_INTEGER end, LARGE_INTEGER freq)
{
  return (double)(end.QuadPart - start.QuadPart) * 1000.0 / (double)freq.QuadPart;
}

static MeasurementResultClass measurement_result_classify_value(double value, double min_limit, double max_limit, MeasurementLimitMode mode)
{
  switch (mode) {
    case LIMIT_MODE_ONLY_MIN:
      if (value < min_limit) return MEAS_RESULT_LOW;
      break;
    case LIMIT_MODE_ONLY_MAX:
      if (value > max_limit) return MEAS_RESULT_HIGH;
      break;
    case LIMIT_MODE_BOTH:
    default:
      if (max_limit > min_limit) {
        if (value < min_limit) return MEAS_RESULT_LOW;
        if (value > max_limit) return MEAS_RESULT_HIGH;
      }
      break;
  }
  return MEAS_RESULT_PASS;
}

static int measurement_result_class_is_pass(MeasurementResultClass cls)
{
  return (cls == MEAS_RESULT_PASS) ? 1 : 0;
}

static void push_history(double* hist, int* hist_pos, int* head, int* count, double value, int position)
{
  int history_cap = clamp_int(g_cfg.config.machine_positions, 1, CHART_SAMPLES);
  *head = clamp_int(*head, 0, history_cap - 1);
  *count = clamp_int(*count, 0, history_cap);

  hist[*head] = value;
  hist_pos[*head] = position;
  *head = (*head + 1) % history_cap;
  if (*count < history_cap) (*count)++;
}

static int ensure_context_edge_scratch(AppState* app, int ctx_index, uint32_t frame_w, uint32_t frame_h)
{
  uint32_t needed = 0;
  double* nbuf = NULL;
  SupervisorRuntimeState* rt = NULL;
  if (!app || ctx_index < 0 || ctx_index >= MAX_SUPERVISORS) return 0;
  needed = (frame_w > frame_h) ? frame_w : frame_h;
  if (needed == 0) return 0;

  rt = &app->sup_rt[ctx_index];
  if (rt->edge_scratch && rt->edge_scratch_cap >= needed) return 1;

  nbuf = (double*)realloc(rt->edge_scratch, sizeof(double) * (size_t)needed * 4u);
  if (!nbuf) return 0;
  rt->edge_scratch = nbuf;
  rt->edge_scratch_cap = needed;
  return 1;
}

static void resolve_roi(const Frame8u* frame, const RectI32* roi,
                        uint32_t* x0, uint32_t* y0, uint32_t* x1, uint32_t* y1)
{
  if (!frame || !frame->data) {
    *x0 = *y0 = *x1 = *y1 = 0;
    return;
  }
  int64_t xmin = frame->margin_left;
  int64_t xmax = (frame->margin_right < frame->width) ? ((int64_t)frame->width - frame->margin_right) : 0;
  int64_t ymin = frame->margin_top;
  int64_t ymax = (frame->margin_bottom < frame->height) ? ((int64_t)frame->height - frame->margin_bottom) : 0;

  if (xmax <= xmin || ymax <= ymin) {
    *x0 = *y0 = *x1 = *y1 = 0;
    return;
  }

  int64_t ix0 = roi ? (int64_t)roi->x : xmin;
  int64_t iy0 = roi ? (int64_t)roi->y : ymin;
  int64_t ix1 = (!roi || roi->w == 0) ? xmax : ix0 + (int64_t)roi->w;
  int64_t iy1 = (!roi || roi->h == 0) ? ymax : iy0 + (int64_t)roi->h;

  if (ix0 < xmin) ix0 = xmin;
  if (iy0 < ymin) iy0 = ymin;
  if (ix0 >= xmax) ix0 = xmin;
  if (iy0 >= ymax) iy0 = ymin;
  if (ix1 < xmin) ix1 = xmin;
  if (iy1 < ymin) iy1 = ymin;
  if (ix1 > xmax) ix1 = xmax;
  if (iy1 > ymax) iy1 = ymax;

  *x0 = (uint32_t)ix0;
  *y0 = (uint32_t)iy0;
  *x1 = (uint32_t)ix1;
  *y1 = (uint32_t)iy1;
}

static const AlgoResult* find_published_result_ref_by_unique_and_result_id(
  const AlgoResult* published_results,
  int published_count,
  const wchar_t* unique_id,
  const wchar_t* result_id)
{
  if (!published_results || published_count <= 0 || !unique_id || !result_id) return NULL;
  for (int i = 0; i < published_count; ++i) {
    const AlgoResult* r = &published_results[i];
    if (!r->valid) continue;
    if (r->unique_id[0] == L'\0') continue;
    if (r->result_id[0] == L'\0') continue;
    if (_wcsicmp(r->unique_id, unique_id) != 0) continue;
    if (_wcsicmp(r->result_id, result_id) != 0) continue;
    return r;
  }
  return NULL;
}

static void publish_result(AlgoResult* published_results,
                           int published_capacity,
                           int* published_count,
                           const wchar_t* unique_id,
                           const wchar_t* result_id,
                           int has_value,
                           double value)
{
  AlgoResult* up = NULL;
  if (!published_results || !published_count || !unique_id || unique_id[0] == L'\0') return;
  if (!result_id || result_id[0] == L'\0') return;
  if (!has_value) return;
  if (*published_count < 0 || *published_count >= published_capacity) return;

  up = &published_results[*published_count];
  (*published_count)++;
  up->valid = 1;
  WSTR_COPY(up->unique_id, unique_id);
  WSTR_COPY(up->result_id, result_id);
  up->result = value;
}

static double measurement_result_compute_output(const MeasurementResult* mr,
                                                int frame_count,
                                                MeasurementResultClass cls,
                                                double fail_value)
{
  double sum = 0.0;
  int count = 0;
  if (!mr) return fail_value;
  if (frame_count < 0) frame_count = 0;
  if (frame_count > MAX_FRAMES) frame_count = MAX_FRAMES;
  if (cls == MEAS_RESULT_FAIL) return fail_value;
  for (int f = 0; f < frame_count; ++f) {
    for (int vi = 0; vi < MAX_MEASUREMENT_VALUES_PER_FRAME; ++vi) {
      const MeasurementValueSample* s = &mr->values[f][vi];
      if (!s->has) continue;
      if (s->pass != cls) continue;
      sum += s->value;
      count += 1;
    }
  }
  if (count <= 0) return fail_value;
  return sum / (double)count;
}

typedef struct InspectExecutionState {
  int cam_index;
  int ctx_index;
  int mcount;
  int ctx_pass;
  int ref_valid;
  double ref_x;
  double ref_y;
  VialRefRois ref_rois;
  int frame_count;
  const Frame8u* frames;
  double ctx_scale_factor;
  int meas_idx_local[MAX_MEASUREMENTS];
  AlgoFn meas_algo_local[MAX_MEASUREMENTS];
  int meas_rejection_local[MAX_MEASUREMENTS];
  double agg_sum[MAX_MEASUREMENTS];
  int agg_cnt[MAX_MEASUREMENTS];
  int agg_low[MAX_MEASUREMENTS];
  int agg_high[MAX_MEASUREMENTS];
  int agg_fail[MAX_MEASUREMENTS];
  double agg_edge_l_sum[MAX_MEASUREMENTS];
  double agg_edge_r_sum[MAX_MEASUREMENTS];
  int agg_edge_cnt[MAX_MEASUREMENTS];
  RectU32 agg_roi[MAX_MEASUREMENTS];
  int agg_roi_valid[MAX_MEASUREMENTS];
  RectU32 agg_roi_first[MAX_MEASUREMENTS];
  int agg_roi_first_valid[MAX_MEASUREMENTS];
  RectU32 agg_roi_last[MAX_MEASUREMENTS];
  int agg_roi_last_valid[MAX_MEASUREMENTS];
  MeasurementResult measurement_result[MAX_MEASUREMENTS];
} InspectExecutionState;

static int setup_frame_source(AppState* app, int cam_index, int ctx_index, const Frame8u** frames_out, int* frame_count_out);
static void run_measurement_loop(InspectExecutionState* st);
static void write_results_locked(AppState* app, int ctx_index, InspectExecutionState* st, double insp_ms);

VOID CALLBACK inspect_work_cb(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work)
{
  (void)instance; (void)work;
  InspWorkBatch* batch = (InspWorkBatch*)context;
  int j = (int)InterlockedIncrement(&batch->next_index) - 1;
  LARGE_INTEGER t0, t1;
  InspectExecutionState st = {0};
  InspWorkCtx* ctx = NULL;
  AppState* app = NULL;
  if (j < 0 || j >= batch->sup_count) return;

  ctx = &batch->ctx[j];
  app = ctx->app;
  st.cam_index = ctx->cam_index;
  st.ctx_index = ctx->ctx_index;
  st.ctx_pass = 1;
  st.ref_valid = 0;
  st.ref_x = 0.0;
  st.ref_y = 0.0;
  memset(&st.ref_rois, 0, sizeof(st.ref_rois));
  st.frame_count = 0;
  st.frames = NULL;
  st.ctx_scale_factor = 1.0;

  st.mcount = g_cfg.recipe.supervisors[st.ctx_index].num_meas;
  if (st.mcount > MAX_MEASUREMENTS) st.mcount = MAX_MEASUREMENTS;
  if (st.ctx_index >= 0 && st.ctx_index < MAX_SUPERVISORS) {
    st.ctx_scale_factor = g_cfg.config.supervisors[st.ctx_index].scale_factor;
    if (st.ctx_scale_factor <= 0.0) st.ctx_scale_factor = 1.0;
  }

  for (int m = 0; m < st.mcount; ++m) {
    int meas_idx = g_cfg.recipe.supervisors[st.ctx_index].meas[m].idx;
    st.meas_rejection_local[m] = g_cfg.recipe.supervisors[st.ctx_index].meas[m].rejection ? 1 : 0;
    st.meas_idx_local[m] = meas_idx;
    st.measurement_result[m].pass = MEAS_RESULT_FAIL;
    st.measurement_result[m].output = MEAS_RESULT_FAIL_OUTPUT_VALUE;
    if (meas_idx < 0 || meas_idx >= g_cfg.recipe.num_measurements) {
      st.meas_algo_local[m] = NULL;
      if (st.meas_rejection_local[m]) st.ctx_pass = 0;
      continue;
    }
    st.meas_algo_local[m] = g_cfg.recipe.meas[meas_idx].algo_fn;
  }

  QueryPerformanceCounter(&t0);
  if (!setup_frame_source(app, st.cam_index, st.ctx_index, &st.frames, &st.frame_count)) {
    st.ctx_pass = 0;
  }
  run_measurement_loop(&st);
  algo_set_edge_scratch(NULL, 0);
  QueryPerformanceCounter(&t1);
  ctx->insp_ms = qpc_ms_since(t0, t1, ctx->freq);

  write_results_locked(app, st.ctx_index, &st, ctx->insp_ms);
}

static int setup_frame_source(AppState* app, int cam_index, int ctx_index, const Frame8u** frames_out, int* frame_count_out)
{
  int frame_count = 0;
  const Frame8u* frames = NULL;
  if (!frames_out || !frame_count_out) return 0;
  *frames_out = NULL;
  *frame_count_out = 0;
  if (!app || cam_index < 0 || cam_index >= app->camera_count) return 0;

  {
    const CameraImageRuntime* ci = &app->cam_image[cam_index];
    frame_count = ci->frame_count;
    if (frame_count > MAX_FRAMES) frame_count = MAX_FRAMES;
    if (frame_count > 0 && ci->image.data && ci->frame_height > 0) {
      frames = ci->frames;
    } else {
      return 0;
    }
  }

  if (!frames || frame_count <= 0) return 0;
  if (!ensure_context_edge_scratch(app, ctx_index, frames[0].width, frames[0].height)) return 0;
  algo_set_edge_scratch(app->sup_rt[ctx_index].edge_scratch, app->sup_rt[ctx_index].edge_scratch_cap);
  *frames_out = frames;
  *frame_count_out = frame_count;
  return 1;
}

static void run_measurement_loop(InspectExecutionState* st)
{
  int require_ref = 0;
  if (!st || st->frame_count <= 0 || !st->frames) return;
  if (g_cfg.recipe.supervisors[st->ctx_index].ref_enabled && g_cfg.recipe.supervisors[st->ctx_index].ref_type == REF_VIAL) {
      require_ref = 1;
  }

  for (int f = 0; f < st->frame_count; ++f) {
      AlgoResult published_results[MAX_MEASUREMENTS * 4] = {0};
      int published_count = 0;
      uint32_t frame_slot = (uint32_t)f;
      const Frame8u* frame = &st->frames[f];
      if (!frame->data) {
        st->ctx_pass = 0;
        for (int m = 0; m < st->mcount; ++m) {
          st->measurement_result[m].values[frame_slot][0].value = 0.0;
          st->measurement_result[m].values[frame_slot][1].value = 0.0;
          st->measurement_result[m].values[frame_slot][0].has = 0;
          st->measurement_result[m].values[frame_slot][1].has = 0;
          st->measurement_result[m].values[frame_slot][0].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].values[frame_slot][1].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].output = MEAS_RESULT_FAIL_OUTPUT_VALUE;
        }
        continue;
      }
      Frame8u frame_view = *frame;
      frame_view.margin_left = g_cfg.config.supervisors[st->ctx_index].margin.x;
      frame_view.margin_top = g_cfg.config.supervisors[st->ctx_index].margin.y;
      frame_view.margin_right = g_cfg.config.supervisors[st->ctx_index].margin.w;
      frame_view.margin_bottom = g_cfg.config.supervisors[st->ctx_index].margin.h;

      int frame_ref_valid = 0;
      double frame_ref_x = 0.0;
      double frame_ref_y = 0.0;
      VialRefRois frame_rois = {0};

      if (require_ref) {
        if (reference_find_vial(&frame_view,
                                g_cfg.recipe.supervisors[st->ctx_index].ref_row_offset,
                                &frame_ref_x, &frame_ref_y, &frame_rois)) {
          frame_ref_valid = 1;
        }
      } else {
        frame_ref_valid = 1;
      }

      if (f == 0) {
        st->ref_valid = frame_ref_valid;
        st->ref_x = frame_ref_x;
        st->ref_y = frame_ref_y;
        st->ref_rois = frame_rois;
      }

      if (require_ref && !frame_ref_valid) {
        st->ctx_pass = 0;
        for (int m = 0; m < st->mcount; ++m) {
          st->measurement_result[m].values[frame_slot][0].value = 0.0;
          st->measurement_result[m].values[frame_slot][1].value = 0.0;
          st->measurement_result[m].values[frame_slot][0].has = 0;
          st->measurement_result[m].values[frame_slot][1].has = 0;
          st->measurement_result[m].values[frame_slot][0].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].values[frame_slot][1].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].output = MEAS_RESULT_FAIL_OUTPUT_VALUE;
        }
        continue;
      }

      for (int m = 0; m < st->mcount; ++m) {
        int meas_idx = st->meas_idx_local[m];
        AlgoFn algo_fn = st->meas_algo_local[m];
        const wchar_t* meas_unique_id = NULL;
        if (meas_idx < 0 || meas_idx >= g_cfg.recipe.num_measurements || !algo_fn) {
          st->measurement_result[m].values[frame_slot][0].value = 0.0;
          st->measurement_result[m].values[frame_slot][1].value = 0.0;
          st->measurement_result[m].values[frame_slot][0].has = 0;
          st->measurement_result[m].values[frame_slot][1].has = 0;
          st->measurement_result[m].values[frame_slot][0].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].values[frame_slot][1].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].pass = MEAS_RESULT_FAIL;
          st->measurement_result[m].output = MEAS_RESULT_FAIL_OUTPUT_VALUE;
          if (st->meas_rejection_local[m]) st->ctx_pass = 0;
          continue;
        }
        meas_unique_id = g_cfg.recipe.meas[meas_idx].unique_id;

        uint32_t x0, y0, x1, y1;
        int32_t base_x = g_cfg.recipe.meas[meas_idx].p.roi.x;
        int32_t base_y = g_cfg.recipe.meas[meas_idx].p.roi.y;
          if (base_x == -1) {
            base_x = (int32_t)frame_view.margin_left;
          } else if (require_ref && frame_ref_valid) {
            int64_t ax = (int64_t)lround(frame_ref_x) + (int64_t)base_x;
            if (ax < INT32_MIN) ax = INT32_MIN;
            if (ax > INT32_MAX) ax = INT32_MAX;
            base_x = (int32_t)ax;
        }
        if (base_y == -1) {
          base_y = (int32_t)frame_view.margin_top;
        } else if (require_ref && frame_ref_valid) {
          int64_t ay = (int64_t)lround(frame_ref_y) + (int64_t)base_y;
          if (ay < INT32_MIN) ay = INT32_MIN;
          if (ay > INT32_MAX) ay = INT32_MAX;
          base_y = (int32_t)ay;
        }
        {
          RectI32 roi = g_cfg.recipe.meas[meas_idx].p.roi;
          roi.x = base_x;
          roi.y = base_y;
          if (roi.w == -1) {
            int64_t eff_w = (int64_t)frame_view.width
                          - (int64_t)frame_view.margin_left
                          - (int64_t)frame_view.margin_right;
            if (eff_w < 0) eff_w = 0;
            if (eff_w > INT32_MAX) eff_w = INT32_MAX;
            roi.w = (int32_t)eff_w;
          }
          if (roi.h == -1) {
            int64_t eff_h = (int64_t)frame_view.height
                          - (int64_t)frame_view.margin_top
                          - (int64_t)frame_view.margin_bottom;
            if (eff_h < 0) eff_h = 0;
            if (eff_h > INT32_MAX) eff_h = INT32_MAX;
            roi.h = (int32_t)eff_h;
          }
          resolve_roi(&frame_view, &roi, &x0, &y0, &x1, &y1);
        }

        RectU32 algo_roi = {0};
        if (x1 > x0) algo_roi.w = x1 - x0;
        if (y1 > y0) algo_roi.h = y1 - y0;
        algo_roi.x = x0;
        algo_roi.y = y0;

        AlgoOut algo_out = {0};
        {
          AlgoParams algo_params = {0};
          const AlgoResult* algo_input_refs[MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS] = {0};
          int algo_input_count = 0;
          int algo_input_valid = 1;
          int algo_required_input_count = 0;
          algo_params.roi = algo_roi;
          algo_params.ctx_index = st->ctx_index;
          algo_params.frame_index = (int)frame_slot;
          algo_params.value_scale = st->ctx_scale_factor;
          algo_required_input_count = algo_required_input_count_from_id(g_cfg.recipe.meas[meas_idx].p.algo_id);
          if (algo_required_input_count < 0 || algo_required_input_count > MAX_SUPERVISOR_TYPE_MEAS_RESULT_REFS) {
            algo_input_valid = 0;
          }
          {
            const SupervisorTypeMeasurementResultRefs* used = &g_cfg.recipe.meas[meas_idx].used_results;
            for (int ur = 0; ur < algo_required_input_count; ++ur) {
              const wchar_t* src_unique = used->items[ur].source_measurement_unique_id;
              const wchar_t* src_result = used->items[ur].result_id;
              if (!src_unique || !src_result || src_unique[0] == L'\0' || src_result[0] == L'\0') {
                algo_input_valid = 0;
                break;
              }
              const AlgoResult* in_ref =
                find_published_result_ref_by_unique_and_result_id(published_results,
                                                                  published_count,
                                                                  src_unique,
                                                                  src_result);
              if (!in_ref) {
                log_errorf(L"Missing algo dependency: ctx=%d frame=%u meas='%ls' requires source_measurement='%ls' result='%ls' (publisher not found yet)",
                           st->ctx_index,
                           frame_slot,
                           meas_unique_id ? meas_unique_id : L"<null>",
                           src_unique,
                           src_result);
                algo_input_valid = 0;
                break;
              }
              algo_input_refs[algo_input_count++] = in_ref;
            }
          }
          algo_params.input_results = algo_input_refs;
          algo_params.input_count = algo_input_count;
          if (algo_input_valid && algo_input_count == algo_required_input_count) {
            algo_fn(&frame_view, &algo_params, &algo_out);
          }
        }
        if (algo_out.first_roi.has || algo_out.last_roi.has) {
          st->agg_roi_first[m] = algo_out.first_roi.value;
          st->agg_roi_first_valid[m] = algo_out.first_roi.has ? 1 : 0;
          st->agg_roi_last[m] = algo_out.last_roi.value;
          st->agg_roi_last_valid[m] = algo_out.last_roi.has ? 1 : 0;
          if (st->agg_roi_first_valid[m]) {
            st->agg_roi[m] = st->agg_roi_first[m];
            st->agg_roi_valid[m] = 1;
          } else if (st->agg_roi_last_valid[m]) {
            st->agg_roi[m] = st->agg_roi_last[m];
            st->agg_roi_valid[m] = 1;
          } else {
            st->agg_roi[m] = algo_roi;
            st->agg_roi_valid[m] = (algo_roi.w > 0 && algo_roi.h > 0) ? 1 : 0;
          }
        } else {
          st->agg_roi[m] = algo_roi;
          st->agg_roi_valid[m] = (algo_roi.w > 0 && algo_roi.h > 0) ? 1 : 0;
          st->agg_roi_first[m] = algo_roi;
          st->agg_roi_first_valid[m] = (algo_roi.w > 0 && algo_roi.h > 0) ? 1 : 0;
          st->agg_roi_last[m].x = 0;
          st->agg_roi_last[m].y = 0;
          st->agg_roi_last[m].w = 0;
          st->agg_roi_last[m].h = 0;
          st->agg_roi_last_valid[m] = 0;
        }
        double minv = g_cfg.recipe.meas[meas_idx].p.min;
        double maxv = g_cfg.recipe.meas[meas_idx].p.max;
        MeasurementLimitMode mode = g_cfg.recipe.meas[meas_idx].limit_mode;
        MeasurementResultClass pass_class = MEAS_RESULT_PASS;
        int values_count = 0;
        MeasurementResultClass first_value_pass = MEAS_RESULT_FAIL;
        MeasurementResultClass last_value_pass = MEAS_RESULT_FAIL;
        int has_low = 0;
        int has_high = 0;
        {
          if (algo_out.first_value.has) {
            double scaled_v = algo_out.first_value.value;
            first_value_pass = measurement_result_classify_value(scaled_v, minv, maxv, mode);
            st->agg_sum[m] += scaled_v;
            st->agg_cnt[m] += 1;
            values_count += 1;
            if (first_value_pass == MEAS_RESULT_LOW) has_low = 1;
            else if (first_value_pass == MEAS_RESULT_HIGH) has_high = 1;
          }
          if (algo_out.last_value.has) {
            double scaled_v = algo_out.last_value.value;
            last_value_pass = measurement_result_classify_value(scaled_v, minv, maxv, mode);
            st->agg_sum[m] += scaled_v;
            st->agg_cnt[m] += 1;
            values_count += 1;
            if (last_value_pass == MEAS_RESULT_LOW) has_low = 1;
            else if (last_value_pass == MEAS_RESULT_HIGH) has_high = 1;
          }
          if (values_count <= 0) {
            pass_class = MEAS_RESULT_FAIL;
          } else if (has_low && has_high) {
            pass_class = MEAS_RESULT_HIGH;
          } else if (has_low) {
            pass_class = MEAS_RESULT_LOW;
          } else if (has_high) {
            pass_class = MEAS_RESULT_HIGH;
          } else {
            pass_class = MEAS_RESULT_PASS;
          }
        }
        st->measurement_result[m].values[frame_slot][0].value = 0.0;
        st->measurement_result[m].values[frame_slot][1].value = 0.0;
        st->measurement_result[m].values[frame_slot][0].has = algo_out.first_value.has ? 1 : 0;
        st->measurement_result[m].values[frame_slot][1].has = algo_out.last_value.has ? 1 : 0;
        st->measurement_result[m].values[frame_slot][0].pass = first_value_pass;
        st->measurement_result[m].values[frame_slot][1].pass = last_value_pass;
        if (st->measurement_result[m].values[frame_slot][0].has) {
          st->measurement_result[m].values[frame_slot][0].value = algo_out.first_value.value;
        }
        if (st->measurement_result[m].values[frame_slot][1].has) {
          st->measurement_result[m].values[frame_slot][1].value = algo_out.last_value.value;
        }
        if (pass_class == MEAS_RESULT_LOW) {
          st->agg_low[m] = 1;
        } else if (pass_class == MEAS_RESULT_HIGH) {
          st->agg_high[m] = 1;
        } else if (pass_class == MEAS_RESULT_FAIL) {
          st->agg_fail[m] = 1;
        }
        if (!measurement_result_class_is_pass(pass_class)) {
          if (st->meas_rejection_local[m]) st->ctx_pass = 0;
        }
        if (algo_out.first_edge.has && algo_out.last_edge.has) {
          st->agg_edge_l_sum[m] += algo_out.first_edge.value;
          st->agg_edge_r_sum[m] += algo_out.last_edge.value;
          st->agg_edge_cnt[m] += 1;
        }
        publish_result(published_results, MAX_MEASUREMENTS * 4, &published_count, meas_unique_id, L"edge_left",   algo_out.first_edge.has,  algo_out.first_edge.value);
        publish_result(published_results, MAX_MEASUREMENTS * 4, &published_count, meas_unique_id, L"edge_right",  algo_out.last_edge.has,   algo_out.last_edge.value);
        publish_result(published_results, MAX_MEASUREMENTS * 4, &published_count, meas_unique_id, L"first_value", algo_out.first_value.has, algo_out.first_value.value);
        publish_result(published_results, MAX_MEASUREMENTS * 4, &published_count, meas_unique_id, L"last_value",  algo_out.last_value.has,  algo_out.last_value.value);
      }
  }
}

static void write_results_locked(AppState* app, int ctx_index, InspectExecutionState* st, double insp_ms)
{
  if (!app || !st) return;
  EnterCriticalSection(&app->status_lock);
  {
    int off = (ctx_index >= 0 && ctx_index < MAX_SUPERVISORS)
      ? g_cfg.config.supervisors[ctx_index].position_offset
      : 0;
    int pos = resolve_position_1based_from_base_and_offset(app->machine_position,
                                                           off,
                                                           g_cfg.config.machine_positions);
    for (int m = 0; m < st->mcount; ++m) {
      int meas_idx = st->meas_idx_local[m];
      MeasurementResultClass out_class = MEAS_RESULT_PASS;
      if (st->agg_cnt[m] <= 0 || st->agg_fail[m]) {
        out_class = MEAS_RESULT_FAIL;
      } else if (st->agg_low[m] && st->agg_high[m]) {
        out_class = MEAS_RESULT_HIGH;
      } else if (st->agg_low[m]) {
        out_class = MEAS_RESULT_LOW;
      } else if (st->agg_high[m]) {
        out_class = MEAS_RESULT_HIGH;
      } else {
        out_class = MEAS_RESULT_PASS;
      }
      st->measurement_result[m].pass = out_class;
      st->measurement_result[m].output = measurement_result_compute_output(&st->measurement_result[m],
                                                                           st->frame_count,
                                                                           out_class,
                                                                           MEAS_RESULT_FAIL_OUTPUT_VALUE);
      push_history(app->sup_rt[ctx_index].meas[m].hist,
                   app->sup_rt[ctx_index].meas[m].hist_pos,
                   &app->sup_rt[ctx_index].meas[m].hist_head,
                   &app->sup_rt[ctx_index].meas[m].hist_count,
                   st->measurement_result[m].output,
                   pos);
      if (meas_idx >= 0 && meas_idx < g_cfg.recipe.num_measurements) {
        WSTR_COPY(app->sup_rt[ctx_index].meas[m].algo_id, g_cfg.recipe.meas[meas_idx].p.algo_id);
      } else {
        WSTR_COPY(app->sup_rt[ctx_index].meas[m].algo_id, L"");
      }
      app->sup_rt[ctx_index].meas[m].frame_count = st->frame_count;
      app->sup_rt[ctx_index].meas[m].result = st->measurement_result[m];
      app->sup_rt[ctx_index].meas[m].roi.has = st->agg_roi_valid[m];
      app->sup_rt[ctx_index].meas[m].roi.value = st->agg_roi[m];
      app->sup_rt[ctx_index].meas[m].roi_first.has = st->agg_roi_first_valid[m];
      app->sup_rt[ctx_index].meas[m].roi_first.value = st->agg_roi_first[m];
      app->sup_rt[ctx_index].meas[m].roi_last.has = st->agg_roi_last_valid[m];
      app->sup_rt[ctx_index].meas[m].roi_last.value = st->agg_roi_last[m];

      if (st->agg_cnt[m] > 0) {
        if (st->agg_edge_cnt[m] > 0) {
          app->sup_rt[ctx_index].meas[m].edge_left.has = 1;
          app->sup_rt[ctx_index].meas[m].edge_left.value = st->agg_edge_l_sum[m] / (double)st->agg_edge_cnt[m];
          app->sup_rt[ctx_index].meas[m].edge_right.has = 1;
          app->sup_rt[ctx_index].meas[m].edge_right.value = st->agg_edge_r_sum[m] / (double)st->agg_edge_cnt[m];
        } else {
          app->sup_rt[ctx_index].meas[m].edge_left.has = 0;
          app->sup_rt[ctx_index].meas[m].edge_left.value = 0.0;
          app->sup_rt[ctx_index].meas[m].edge_right.has = 0;
          app->sup_rt[ctx_index].meas[m].edge_right.value = 0.0;
        }
      } else {
        app->sup_rt[ctx_index].meas[m].edge_left.has = 0;
        app->sup_rt[ctx_index].meas[m].edge_left.value = 0.0;
        app->sup_rt[ctx_index].meas[m].edge_right.has = 0;
        app->sup_rt[ctx_index].meas[m].edge_right.value = 0.0;
      }
    }
    app->sup_rt[ctx_index].has_result = 1;
    app->sup_rt[ctx_index].pass = st->ctx_pass;
    app->sup_rt[ctx_index].position_1based = pos;
    app->sup_rt[ctx_index].inspect_ms = insp_ms;
    app->sup_rt[ctx_index].ref.valid = st->ref_valid;
    app->sup_rt[ctx_index].ref.x = st->ref_x;
    app->sup_rt[ctx_index].ref.y = st->ref_y;
    app->sup_rt[ctx_index].ref.lr_roi_valid = st->ref_rois.has_lr_band;
    app->sup_rt[ctx_index].ref.lr_roi = st->ref_rois.lr_band;
    app->sup_rt[ctx_index].ref.bottom_roi_valid = st->ref_rois.has_bottom_band;
    app->sup_rt[ctx_index].ref.bottom_roi = st->ref_rois.bottom_band;
  }
  LeaveCriticalSection(&app->status_lock);
}





