#include "algos.h"
#include "config.h"
#include <wchar.h>

// Simple handmade inspection:
// - threshold image
// - find widest contiguous bright run in a central row
static int grad_at_x(const uint8_t* row, int x)
{
  return (int)row[x + 2] + (int)row[x + 1] - (int)row[x - 1] - (int)row[x - 2];
}

static int grad_at_x_rev(const uint8_t* row, int x)
{
  return (int)row[x - 2] + (int)row[x - 1] - (int)row[x + 1] - (int)row[x + 2];
}

static int grad_at_y(const Frame8u* frame, int x, int y)
{
  const uint8_t* row0 = frame->data + (y - 2) * frame->stride;
  const uint8_t* row1 = frame->data + (y - 1) * frame->stride;
  const uint8_t* row3 = frame->data + (y + 1) * frame->stride;
  const uint8_t* row4 = frame->data + (y + 2) * frame->stride;
  return (int)row4[x] + (int)row3[x] - (int)row1[x] - (int)row0[x];
}

static int grad_at_y_rev(const Frame8u* frame, int x, int y)
{
  const uint8_t* row0 = frame->data + (y - 2) * frame->stride;
  const uint8_t* row1 = frame->data + (y - 1) * frame->stride;
  const uint8_t* row3 = frame->data + (y + 1) * frame->stride;
  const uint8_t* row4 = frame->data + (y + 2) * frame->stride;
  return (int)row0[x] + (int)row1[x] - (int)row3[x] - (int)row4[x];
}

static int recipe_gradient_threshold(void)
{
  int threshold_intensity_pct = clamp_int((int)g_cfg.recipe.threshold_intensity, 0, 100);
  int effective_pct = 100 - threshold_intensity_pct;
  return (effective_pct * 510) / 100;
}

static double subpixel_peak(const uint8_t* row, int x, int xmin, int xmax)
{
  if (x - 1 < xmin || x + 1 > xmax) return (double)x;
  double g0 = (double)grad_at_x(row, x);
  double g1 = (double)grad_at_x(row, x - 1);
  double g2 = (double)grad_at_x(row, x + 1);
  double denom = (g1 - 2.0 * g0 + g2);
  if (denom == 0.0) return (double)x;
  double offset = 0.5 * (g1 - g2) / denom;
  return (double)x + offset;
}

static double subpixel_peak_y(const Frame8u* frame, int x, int y, int ymin, int ymax)
{
  if (y - 1 < ymin || y + 1 > ymax) return (double)y;
  double g0 = (double)grad_at_y(frame, x, y);
  double g1 = (double)grad_at_y(frame, x, y - 1);
  double g2 = (double)grad_at_y(frame, x, y + 1);
  double denom = (g1 - 2.0 * g0 + g2);
  if (denom == 0.0) return (double)y;
  double offset = 0.5 * (g1 - g2) / denom;
  return (double)y + offset;
}

static double subpixel_peak_y_rev(const Frame8u* frame, int x, int y, int ymin, int ymax)
{
  if (y - 1 < ymin || y + 1 > ymax) return (double)y;
  double g0 = (double)grad_at_y_rev(frame, x, y);
  double g1 = (double)grad_at_y_rev(frame, x, y - 1);
  double g2 = (double)grad_at_y_rev(frame, x, y + 1);
  double denom = (g1 - 2.0 * g0 + g2);
  if (denom == 0.0) return (double)y;
  double offset = 0.5 * (g1 - g2) / denom;
  return (double)y + offset;
}

enum {
  DIST_NEED_MINMAX = 1 << 0,
  DIST_NEED_LINES  = 1 << 1
};

typedef struct Edge {
  double x;
  double y;
} Edge;

typedef struct EdgeSamples {
  Edge* left;
  Edge* right;
  uint32_t count;
} EdgeSamples;

static __declspec(thread) double* g_edge_scratch_data = NULL;
static __declspec(thread) uint32_t g_edge_scratch_cap = 0;

void algo_set_edge_scratch(double* scratch_data, uint32_t scratch_cap)
{
  g_edge_scratch_data = scratch_data;
  g_edge_scratch_cap = scratch_cap;
}

static int edge_scratch_ensure_for_frame(const Frame8u* frame, EdgeSamples* out)
{
  uint32_t needed = 0;
  if (!out) return 0;
  if (!frame || frame->width == 0 || frame->height == 0) return 0;
  needed = (frame->width > frame->height) ? frame->width : frame->height;
  if (needed == 0) return 0;
  if (!g_edge_scratch_data || g_edge_scratch_cap < needed) return 0;
  out->left = (Edge*)g_edge_scratch_data;
  out->right = (Edge*)(g_edge_scratch_data + g_edge_scratch_cap * 2u);
  out->count = 0;
  return 1;
}

static uint32_t edge_search_rows(const Frame8u* frame, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1,
                                 EdgeSamples* samples)
{
  if (!frame || !frame->data || frame->height == 0 || !samples) return 0;
  const int k = 2; // 5-tap edge filter: [-2 -1 0 +1 +2]
  // Max gradient for 8-bit with this kernel is 510.
  // threshold_intensity is interpreted as 0..100% and applied inversely:
  // higher intensity => lower applied threshold.
  int grad_thresh = recipe_gradient_threshold();
  uint32_t count = 0;

  for (uint32_t y = y0; y < y1; ++y) {
    const uint8_t* row = frame->data + y * frame->stride;
    int left_edge = -1;
    int right_edge = -1;
    double left_edge_sub = -1.0;
    double right_edge_sub = -1.0;

    // Light-to-dark edge: negative gradient. Search from left.
    int found_left = 0;
    int best_g_left = 0;
    for (uint32_t x = x0 + k; x + k < x1; ++x) {
      int grad = grad_at_x(row, (int)x);
      if (!found_left) {
        if (grad <= -grad_thresh) {
          found_left = 1;
          best_g_left = grad;
          left_edge = (int)x;
        }
      } else {
        if (grad < best_g_left) {
          best_g_left = grad;
          left_edge = (int)x;
        } else if (grad > best_g_left) {
          break; // passed local maximum (most negative)
        }
      }
    }
    if (left_edge >= 0) {
      left_edge_sub = subpixel_peak(row, left_edge, (int)x0 + k, (int)x1 - 1 - k);
    }

    // Search from right using reversed gradient (same sign threshold as left).
    int found_right = 0;
    int best_g_right = 0;
    for (int x = (int)x1 - 1 - k; x - k >= (int)x0; --x) {
      int grad = grad_at_x_rev(row, x);
      if (!found_right) {
        if (grad <= -grad_thresh) {
          found_right = 1;
          best_g_right = grad;
          right_edge = x;
        }
      } else {
        if (grad < best_g_right) {
          best_g_right = grad;
          right_edge = x;
        } else if (grad > best_g_right) {
          break; // passed local maximum (most negative)
        }
      }
    }
    if (right_edge >= 0) {
      right_edge_sub = subpixel_peak(row, right_edge, (int)x0 + k, (int)x1 - 1 - k);
    }

    if (left_edge >= 0 && right_edge >= 0 && right_edge > left_edge) {
      double l = (left_edge_sub >= 0.0) ? left_edge_sub : (double)left_edge;
      double r = (right_edge_sub >= 0.0) ? right_edge_sub : (double)right_edge;
      samples->left[count].x = l;
      samples->left[count].y = (double)y;
      samples->right[count].x = r;
      samples->right[count].y = (double)y;
      ++count;
    }
  }
  samples->count = count;
  return count;
}

static void edge_compute_mean(const EdgeSamples* samples, Edge* left_edge, Edge* right_edge)
{
  if (!samples || samples->count == 0) {
    if (left_edge) {
      left_edge->x = -1.0;
      left_edge->y = -1.0;
    }
    if (right_edge) {
      right_edge->x = -1.0;
      right_edge->y = -1.0;
    }
    return;
  }
  double left_sum = 0.0;
  double right_sum = 0.0;
  double y_sum = 0.0;
  for (uint32_t i = 0; i < samples->count; ++i) {
    left_sum += samples->left[i].x;
    right_sum += samples->right[i].x;
    y_sum += samples->left[i].y;
  }
  if (left_edge) {
    left_edge->x = left_sum / (double)samples->count;
    left_edge->y = y_sum / (double)samples->count;
  }
  if (right_edge) {
    right_edge->x = right_sum / (double)samples->count;
    right_edge->y = y_sum / (double)samples->count;
  }
}

static void edge_compute_minmax(const EdgeSamples* samples,
                                Edge* min_left_edge, Edge* min_right_edge,
                                Edge* max_left_edge, Edge* max_right_edge,
                                double* min_out, double* max_out)
{
  if (!samples || samples->count == 0) {
    if (min_left_edge) { min_left_edge->x = -1.0; min_left_edge->y = -1.0; }
    if (min_right_edge) { min_right_edge->x = -1.0; min_right_edge->y = -1.0; }
    if (max_left_edge) { max_left_edge->x = -1.0; max_left_edge->y = -1.0; }
    if (max_right_edge) { max_right_edge->x = -1.0; max_right_edge->y = -1.0; }
    if (min_out) *min_out = 0.0;
    if (max_out) *max_out = 0.0;
    return;
  }
  double min_dist = 0.0;
  double max_dist = 0.0;
  uint32_t min_i = 0;
  uint32_t max_i = 0;
  for (uint32_t i = 0; i < samples->count; ++i) {
    double dist = samples->right[i].x - samples->left[i].x;
    if (i == 0 || dist < min_dist) {
      min_dist = dist;
      min_i = i;
    }
    if (i == 0 || dist > max_dist) {
      max_dist = dist;
      max_i = i;
    }
  }
  if (min_left_edge) *min_left_edge = samples->left[min_i];
  if (min_right_edge) *min_right_edge = samples->right[min_i];
  if (max_left_edge) *max_left_edge = samples->left[max_i];
  if (max_right_edge) *max_right_edge = samples->right[max_i];
  if (min_out) *min_out = min_dist;
  if (max_out) *max_out = max_dist;
}

static void edge_fit_lines(const EdgeSamples* samples, double left_avg, double right_avg, EdgeLines* lines_out)
{
  if (!lines_out) return;
  if (!samples || samples->count == 0) {
    lines_out->left_m = 0.0;
    lines_out->left_b = 0.0;
    lines_out->right_m = 0.0;
    lines_out->right_b = 0.0;
    return;
  }
  double sum_y = 0.0;
  double sum_yy = 0.0;
  double sum_xl = 0.0;
  double sum_xl_y = 0.0;
  double sum_xr = 0.0;
  double sum_xr_y = 0.0;
  for (uint32_t i = 0; i < samples->count; ++i) {
    double yy = samples->left[i].y;
    double xl = samples->left[i].x;
    double xr = samples->right[i].x;
    sum_y += yy;
    sum_yy += yy * yy;
    sum_xl += xl;
    sum_xl_y += xl * yy;
    sum_xr += xr;
    sum_xr_y += xr * yy;
  }
  double denom = (double)samples->count * sum_yy - sum_y * sum_y;
  if (fabs(denom) < 1e-9) {
    lines_out->left_m = 0.0;
    lines_out->left_b = left_avg;
    lines_out->right_m = 0.0;
    lines_out->right_b = right_avg;
  } else {
    lines_out->left_m = ((double)samples->count * sum_xl_y - sum_y * sum_xl) / denom;
    lines_out->left_b = (sum_xl - lines_out->left_m * sum_y) / (double)samples->count;
    lines_out->right_m = ((double)samples->count * sum_xr_y - sum_y * sum_xr) / denom;
    lines_out->right_b = (sum_xr - lines_out->right_m * sum_y) / (double)samples->count;
  }
}

int reference_find_vial(const Frame8u* frame,
                        uint32_t row_offset,
                        double* out_x, double* out_y,
                        VialRefRois* rois_out)
{
  if (!frame || !frame->data || frame->width == 0 || frame->height == 0) return 0;
  if (!out_x || !out_y) return 0;
  if (rois_out) memset(rois_out, 0, sizeof(*rois_out));

  uint32_t x0 = frame->margin_left;
  uint32_t x1 = (frame->margin_right < frame->width) ? (frame->width - frame->margin_right) : 0;
  uint32_t y0 = frame->margin_top;
  uint32_t y1 = (frame->margin_bottom < frame->height) ? (frame->height - frame->margin_bottom) : 0;
  if (x1 <= x0 || y1 <= y0) return 0;

  uint32_t band_y0 = row_offset;
  if (band_y0 < y0) band_y0 = y0;
  if (band_y0 >= y1) band_y0 = y1 - 1;
  uint32_t band_y1 = band_y0 + 32;
  if (band_y1 > y1) band_y1 = y1;
  if (band_y1 <= band_y0) return 0;
  if (rois_out) {
    rois_out->has_lr_band = 1;
    rois_out->lr_band.x = x0;
    rois_out->lr_band.y = band_y0;
    rois_out->lr_band.w = (x1 > x0) ? (x1 - x0) : 0;
    rois_out->lr_band.h = (band_y1 > band_y0) ? (band_y1 - band_y0) : 0;
  }

  uint32_t max_rows = band_y1 - band_y0;
  EdgeSamples samples = {0};
  if (max_rows == 0) return 0;
  if (!edge_scratch_ensure_for_frame(frame, &samples)) return 0;

  edge_search_rows(frame, x0, band_y0, x1, band_y1, &samples);
  if (samples.count == 0) return 0;

  Edge left_edge = {-1.0, -1.0};
  Edge right_edge = {-1.0, -1.0};
  double left_avg = -1.0;
  double right_avg = -1.0;
  edge_compute_mean(&samples, &left_edge, &right_edge);
  left_avg = left_edge.x;
  right_avg = right_edge.x;
  if (right_avg <= left_avg) return 0;

  double x_center = 0.5 * (left_avg + right_avg);
  int xc = (int)lround(x_center);
  int k = 2;
  int xw0 = xc - 32;
  int xw1 = xc + 32;
  if (xw0 < (int)x0) xw0 = (int)x0;
  if (xw1 > (int)x1 - 1) xw1 = (int)x1 - 1;
  if ((xw1 - xw0) < (2 * k + 1)) return 0;
  if (rois_out) {
    rois_out->has_bottom_band = 1;
    rois_out->bottom_band.x = (uint32_t)xw0;
    rois_out->bottom_band.y = y0;
    rois_out->bottom_band.w = (uint32_t)(xw1 + 1) - rois_out->bottom_band.x;
    rois_out->bottom_band.h = (y1 > y0) ? (y1 - y0) : 0;
  }

  int ymin = (int)y0 + k;
  int ymax = (int)y1 - 1 - k;
  if (ymin > ymax) return 0;
  int grad_thresh = recipe_gradient_threshold();

  double y_sum = 0.0;
  int y_count = 0;
  for (int x = xw0 + k; x <= xw1 - k; ++x) {
    int found = 0;
    int best_g = 0;
    int best_y = -1;
    for (int y = ymax; y >= ymin; --y) {
      int grad = grad_at_y_rev(frame, x, y);
      if (!found) {
        if (grad <= -grad_thresh) {
          found = 1;
          best_g = grad;
          best_y = y;
        }
      } else {
        if (grad < best_g) {
          best_g = grad;
          best_y = y;
        } else if (grad > best_g) {
          break;
        }
      }
    }
    if (found && best_y >= 0) {
      double ys = subpixel_peak_y_rev(frame, x, best_y, ymin, ymax);
      y_sum += ys;
      ++y_count;
    }
  }

  if (y_count == 0) return 0;
  double y_ref = y_sum / (double)y_count;
  *out_x = x_center;
  *out_y = y_ref;
  return 1;
}

static void distance_reset_outputs(double* left_avg_out, double* right_avg_out, double* min_out, double* max_out,
                                   EdgeLines* lines_out)
{
  if (left_avg_out) *left_avg_out = -1.0;
  if (right_avg_out) *right_avg_out = -1.0;
  if (min_out) *min_out = 0.0;
  if (max_out) *max_out = 0.0;
  if (lines_out) {
    lines_out->left_m = 0.0;
    lines_out->left_b = 0.0;
    lines_out->right_m = 0.0;
    lines_out->right_b = 0.0;
  }
}

static void distance_set_lines(EdgeLines* lines_out, const EdgeSamples* samples, double left_avg, double right_avg, int flags)
{
  if (!lines_out) return;
  if (flags & DIST_NEED_LINES) {
    edge_fit_lines(samples, left_avg, right_avg, lines_out);
  } else {
    lines_out->left_m = 0.0;
    lines_out->left_b = left_avg;
    lines_out->right_m = 0.0;
    lines_out->right_b = right_avg;
  }
}

static int distance_compute_mean_edges(const EdgeSamples* samples, double* left_avg, double* right_avg)
{
  Edge left_edge = {-1.0, -1.0};
  Edge right_edge = {-1.0, -1.0};
  if (!samples || !left_avg || !right_avg) return 0;
  edge_compute_mean(samples, &left_edge, &right_edge);
  *left_avg = left_edge.x;
  *right_avg = right_edge.x;
  return (*right_avg > *left_avg);
}

static int distance_prepare_samples(const Frame8u* frame, RectU32 roi,
                                    EdgeSamples* samples,
                                    double* left_avg_out, double* right_avg_out, double* min_out, double* max_out,
                                    EdgeLines* lines_out)
{
  uint32_t x0 = roi.x;
  uint32_t y0 = roi.y;
  uint32_t x1 = roi.x + roi.w;
  uint32_t y1 = roi.y + roi.h;
  if (!samples) return 0;
  if (!frame || !frame->data || frame->height == 0 || y1 <= y0) {
    distance_reset_outputs(left_avg_out, right_avg_out, min_out, max_out, lines_out);
    return 0;
  }
  if (!edge_scratch_ensure_for_frame(frame, samples)) {
    distance_reset_outputs(left_avg_out, right_avg_out, min_out, max_out, lines_out);
    return 0;
  }
  edge_search_rows(frame, x0, y0, x1, y1, samples);
  if (samples->count == 0) {
    distance_reset_outputs(left_avg_out, right_avg_out, min_out, max_out, lines_out);
    return 0;
  }
  return 1;
}

static double distance_eval_mean(const EdgeSamples* samples, double* left_avg_out, double* right_avg_out,
                                 EdgeLines* lines_out, int flags)
{
  double left_avg = -1.0;
  double right_avg = -1.0;
  if (!distance_compute_mean_edges(samples, &left_avg, &right_avg)) {
    if (left_avg_out) *left_avg_out = left_avg;
    if (right_avg_out) *right_avg_out = right_avg;
    distance_set_lines(lines_out, NULL, left_avg, right_avg, 0);
    return 0.0;
  }

  if (left_avg_out) *left_avg_out = left_avg;
  if (right_avg_out) *right_avg_out = right_avg;
  distance_set_lines(lines_out, samples, left_avg, right_avg, flags);
  return right_avg - left_avg;
}

static double distance_eval_min(const EdgeSamples* samples, double* left_avg_out, double* right_avg_out,
                                double* min_out, double* max_out, EdgeLines* lines_out, int flags)
{
  double left_avg = -1.0;
  double right_avg = -1.0;
  if (!distance_compute_mean_edges(samples, &left_avg, &right_avg)) {
    if (left_avg_out) *left_avg_out = left_avg;
    if (right_avg_out) *right_avg_out = right_avg;
    if (min_out) *min_out = 0.0;
    if (max_out) *max_out = 0.0;
    distance_set_lines(lines_out, NULL, left_avg, right_avg, 0);
    return 0.0;
  }

  double minv = 0.0;
  double maxv = 0.0;
  edge_compute_minmax(samples, NULL, NULL, NULL, NULL, &minv, &maxv);
  if (left_avg_out) *left_avg_out = left_avg;
  if (right_avg_out) *right_avg_out = right_avg;
  if (min_out) *min_out = minv;
  if (max_out) *max_out = maxv;
  distance_set_lines(lines_out, samples, left_avg, right_avg, flags);
  return minv;
}

static double distance_eval_max(const EdgeSamples* samples, double* left_avg_out, double* right_avg_out,
                                double* min_out, double* max_out, EdgeLines* lines_out, int flags)
{
  double left_avg = -1.0;
  double right_avg = -1.0;
  if (!distance_compute_mean_edges(samples, &left_avg, &right_avg)) {
    if (left_avg_out) *left_avg_out = left_avg;
    if (right_avg_out) *right_avg_out = right_avg;
    if (min_out) *min_out = 0.0;
    if (max_out) *max_out = 0.0;
    distance_set_lines(lines_out, NULL, left_avg, right_avg, 0);
    return 0.0;
  }

  double minv = 0.0;
  double maxv = 0.0;
  edge_compute_minmax(samples, NULL, NULL, NULL, NULL, &minv, &maxv);
  if (left_avg_out) *left_avg_out = left_avg;
  if (right_avg_out) *right_avg_out = right_avg;
  if (min_out) *min_out = minv;
  if (max_out) *max_out = maxv;
  distance_set_lines(lines_out, samples, left_avg, right_avg, flags);
  return maxv;
}

static void algo_measurement_out_reset(AlgoOut* out)
{
  if (!out) return;
  out->first_roi.has = 0;
  out->first_roi.value.x = 0;
  out->first_roi.value.y = 0;
  out->first_roi.value.w = 0;
  out->first_roi.value.h = 0;
  out->last_roi.has = 0;
  out->last_roi.value.x = 0;
  out->last_roi.value.y = 0;
  out->last_roi.value.w = 0;
  out->last_roi.value.h = 0;
  out->first_edge.has = 0;
  out->first_edge.value = 0.0;
  out->last_edge.has = 0;
  out->last_edge.value = 0.0;
  out->first_value.has = 0;
  out->first_value.value = 0.0;
  out->last_value.has = 0;
  out->last_value.value = 0.0;
}

static double algo_params_value_scale(const AlgoParams* params)
{
  if (!params) return 1.0;
  if (params->value_scale <= 0.0) return 1.0;
  return params->value_scale;
}

void algo_mean_distance(const Frame8u* frame, const AlgoParams* params,
                        AlgoOut* out)
{
  RectU32 roi = {0};
  double left_avg = -1.0;
  double right_avg = -1.0;
  double value = 0.0;
  algo_measurement_out_reset(out);
  if (params) roi = params->roi;
  EdgeSamples samples = {0};
  if (!distance_prepare_samples(frame, roi, &samples,
                                &left_avg, &right_avg, NULL, NULL, NULL)) {
    return;
  }
  value = distance_eval_mean(&samples, &left_avg, &right_avg, NULL, 0);
  if (!out) return;
  out->first_value.has = 1;
  out->first_value.value = value * algo_params_value_scale(params);
  if (left_avg >= 0.0) {
    out->first_edge.has = 1;
    out->first_edge.value = left_avg;
  }
  if (right_avg >= 0.0) {
    out->last_edge.has = 1;
    out->last_edge.value = right_avg;
  }
}

void algo_min_distance(const Frame8u* frame, const AlgoParams* params,
                       AlgoOut* out)
{
  RectU32 roi = {0};
  double left_avg = -1.0;
  double right_avg = -1.0;
  double minv = 0.0;
  double value = 0.0;
  algo_measurement_out_reset(out);
  if (params) roi = params->roi;
  EdgeSamples samples = {0};
  if (!distance_prepare_samples(frame, roi, &samples,
                                &left_avg, &right_avg, &minv, NULL, NULL)) {
    return;
  }
  value = distance_eval_min(&samples, &left_avg, &right_avg, &minv, NULL, NULL, DIST_NEED_MINMAX);
  if (!out) return;
  out->first_value.has = 1;
  out->first_value.value = value * algo_params_value_scale(params);
  if (left_avg >= 0.0) {
    out->first_edge.has = 1;
    out->first_edge.value = left_avg;
  }
  if (right_avg >= 0.0) {
    out->last_edge.has = 1;
    out->last_edge.value = right_avg;
  }
}

void algo_max_distance(const Frame8u* frame, const AlgoParams* params,
                       AlgoOut* out)
{
  RectU32 roi = {0};
  double left_avg = -1.0;
  double right_avg = -1.0;
  double maxv = 0.0;
  double value = 0.0;
  algo_measurement_out_reset(out);
  if (params) roi = params->roi;
  EdgeSamples samples = {0};
  if (!distance_prepare_samples(frame, roi, &samples,
                                &left_avg, &right_avg, NULL, &maxv, NULL)) {
    return;
  }
  value = distance_eval_max(&samples, &left_avg, &right_avg, NULL, &maxv, NULL, DIST_NEED_MINMAX);
  if (!out) return;
  out->first_value.has = 1;
  out->first_value.value = value * algo_params_value_scale(params);
  if (left_avg >= 0.0) {
    out->first_edge.has = 1;
    out->first_edge.value = left_avg;
  }
  if (right_avg >= 0.0) {
    out->last_edge.has = 1;
    out->last_edge.value = right_avg;
  }
}

static int algo_params_get_input_result_at(const AlgoParams* params,
                                           int input_index,
                                           double* out_value)
{
  if (!params || !params->input_results || !out_value) {
    return 0;
  }
  if (input_index < 0 || input_index >= params->input_count) return 0;
  const AlgoResult* in = params->input_results[input_index];
  if (!in || !in->valid) return 0;
  *out_value = in->result;
  return 1;
}

static int build_side_rect(const Frame8u* frame,
                           const RectU32* base_roi,
                           double x_start,
                           double x_end,
                           RectU32* out_roi,
                           RectU32* out_img_rect)
{
  RectU32 side_roi = {0};
  double x_d = x_start;
  double w_d = x_end - x_start;
  if (!frame || !base_roi || !out_img_rect) return 0;
  side_roi = *base_roi;
  if (w_d <= 0.0) return 0;
  if (x_d < 0.0) x_d = 0.0;
  if (x_d > (double)UINT32_MAX) x_d = (double)UINT32_MAX;
  if (w_d > (double)UINT32_MAX) w_d = (double)UINT32_MAX;
  side_roi.x = (uint32_t)(x_d + 0.5);
  side_roi.w = (uint32_t)(w_d + 0.5);
  {
    uint64_t x0 = (uint64_t)side_roi.x;
    uint64_t y0 = (uint64_t)side_roi.y;
    uint64_t x1 = x0 + (uint64_t)side_roi.w;
    uint64_t y1 = y0 + (uint64_t)side_roi.h;
    if (x0 >= frame->width || y0 >= frame->height) return 0;
    if (x1 > frame->width) x1 = frame->width;
    if (y1 > frame->height) y1 = frame->height;
    if (x1 <= x0 || y1 <= y0) return 0;
    out_img_rect->x = (uint32_t)x0;
    out_img_rect->y = (uint32_t)y0;
    out_img_rect->w = (uint32_t)(x1 - x0);
    out_img_rect->h = (uint32_t)(y1 - y0);
  }
  if (out_roi) *out_roi = side_roi;
  return 1;
}

static int trim_horizontal_roi_to_middle_three_fifths(RectU32* rect)
{
  uint64_t x0 = 0;
  uint64_t x1 = 0;
  uint64_t w = 0;
  double step = 0.0;
  uint64_t nx0 = 0;
  uint64_t nx1 = 0;
  if (!rect) return 0;
  if (rect->w == 0 || rect->h == 0) return 0;
  x0 = (uint64_t)rect->x;
  x1 = x0 + (uint64_t)rect->w;
  if (x1 <= x0) return 0;

  w = x1 - x0;
  step = (double)w / 5.0;
  nx0 = x0 + (uint64_t)(step + 0.5);
  nx1 = x0 + (uint64_t)(step * 4.0 + 0.5);
  if (nx1 <= nx0) return 0;
  if (nx0 > UINT32_MAX || nx1 > UINT32_MAX) return 0;

  rect->x = (uint32_t)nx0;
  rect->w = (uint32_t)(nx1 - nx0);
  return (rect->w > 0) ? 1 : 0;
}

static int detect_vertical_edge_angle(const Frame8u* frame,
                                      const RectU32* img_rect,
                                      double* out_angle_deg)
{
  const int k = 2;
  int grad_thresh = 0;
  uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  int xmin = 0, xmax = -1, ymin = 0, ymax = -1;
  double sum_x = 0.0, sum_y = 0.0, sum_xx = 0.0, sum_xy = 0.0;
  int n = 0;
  if (!frame || !img_rect || !out_angle_deg) return 0;
  if (!frame->data || frame->width == 0 || frame->height == 0) return 0;
  x0 = img_rect->x;
  y0 = img_rect->y;
  x1 = x0 + img_rect->w;
  y1 = y0 + img_rect->h;
  if (x0 >= frame->width || y0 >= frame->height) return 0;
  if (x1 > frame->width) x1 = frame->width;
  if (y1 > frame->height) y1 = frame->height;
  if (x1 <= x0 || y1 <= y0) return 0;

  xmin = (int)x0 + k;
  xmax = (int)x1 - 1 - k;
  ymin = (int)y0 + k;
  ymax = (int)y1 - 1 - k;
  if (xmin > xmax || ymin > ymax) return 0;

  grad_thresh = recipe_gradient_threshold();
  for (int x = xmin; x <= xmax; ++x) {
    int found = 0;
    int best_g = 0;
    int best_y = -1;
    for (int y = ymax; y >= ymin; --y) {
      int grad = grad_at_y_rev(frame, x, y);
      if (!found) {
        if (grad <= -grad_thresh) {
          found = 1;
          best_g = grad;
          best_y = y;
        }
      } else {
        if (grad < best_g) {
          best_g = grad;
          best_y = y;
        } else if (grad > best_g) {
          break;
        }
      }
    }
    if (found && best_y >= 0) {
      double xd = (double)x;
      double yd = subpixel_peak_y_rev(frame, x, best_y, ymin, ymax);
      sum_x += xd;
      sum_y += yd;
      sum_xx += xd * xd;
      sum_xy += xd * yd;
      ++n;
    }
  }
  if (n < 2) return 0;

  {
    double nd = (double)n;
    double denom = nd * sum_xx - sum_x * sum_x;
    if (fabs(denom) < 1e-9) return 0;
    double m = (nd * sum_xy - sum_x * sum_y) / denom;
    double angle_deg = atan(m) * (180.0 / 3.14159265358979323846);
    if (angle_deg < 0.0) angle_deg = -angle_deg;
    *out_angle_deg = angle_deg;
  }
  return 1;
}

void algo_shoulder_angle(const Frame8u* frame, const AlgoParams* params,
                         AlgoOut* out)
{
  RectU32 work_roi = {0};
  double left_angle = -1.0;
  double right_angle = -1.0;
  int has_left_angle = 0;
  int has_right_angle = 0;
  algo_measurement_out_reset(out);
  if (params) work_roi = params->roi;
  if (frame && params && frame->width > 0) {
    // Input ordering is defined by SupervisorTypeMeasurementConfig.used_results.
    // For shoulder angle we expect:
    //   0 -> outer_left edge
    //   1 -> inner_left edge
    //   2 -> inner_right edge
    //   3 -> outer_right edge
    double outer_left = 0.0;
    double inner_left = 0.0;
    double inner_right = 0.0;
    double outer_right = 0.0;
    int has_outer_left = algo_params_get_input_result_at(params, 0, &outer_left);
    int has_inner_left = algo_params_get_input_result_at(params, 1, &inner_left);
    int has_inner_right = algo_params_get_input_result_at(params, 2, &inner_right);
    int has_outer_right = algo_params_get_input_result_at(params, 3, &outer_right);
    if (has_outer_left && has_inner_left && has_inner_right && has_outer_right) {
      RectU32 left_img_rect = {0};
      RectU32 right_img_rect = {0};
      int has_left_img_rect = build_side_rect(frame, &work_roi,
                                              outer_left, inner_left,
                                              NULL, &left_img_rect);

      // Left-side specific shoulder-angle logic will be added here.
      if (has_left_img_rect && trim_horizontal_roi_to_middle_three_fifths(&left_img_rect)) {
        has_left_angle = detect_vertical_edge_angle(frame, &left_img_rect, &left_angle);
      }

      int has_right_img_rect = build_side_rect(frame, &work_roi,
                                               inner_right, outer_right,
                                               NULL, &right_img_rect);

      // Right-side specific shoulder-angle logic will be added here.
      if (has_right_img_rect && trim_horizontal_roi_to_middle_three_fifths(&right_img_rect)) {
        has_right_angle = detect_vertical_edge_angle(frame, &right_img_rect, &right_angle);
      }
      if (out) {
        if (has_left_img_rect) {
          out->first_roi.has = 1;
          out->first_roi.value = left_img_rect;
        }
        if (has_right_img_rect) {
          out->last_roi.has = 1;
          out->last_roi.value = right_img_rect;
        }
      }
    }
  }
  if (out) {
    if (has_left_angle) {
      out->first_value.has = 1;
      out->first_value.value = left_angle;
    }
    if (has_right_angle) {
      out->last_value.has = 1;
      out->last_value.value = right_angle;
    }
  }
}
