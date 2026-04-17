#pragma once

#include "common.h"
#include "config_runtime.h"

typedef struct AlgoResult {
  int valid;
  wchar_t unique_id[MAX_MEASUREMENTS];
  wchar_t result_id[MAX_MEASUREMENTS];
  double result;
} AlgoResult;

typedef struct AlgoParams {
  RectU32 roi;
  int ctx_index;
  int frame_index;
  double value_scale;
  const AlgoResult* const* input_results;
  int input_count;
} AlgoParams;

typedef struct AlgoOut {
  RoiSample first_roi;
  RoiSample last_roi;
  ScalarSample first_edge;
  ScalarSample last_edge;
  // Scalar output sample #1 for this measurement.
  // When both first/last are present, they must represent comparable quantities
  // for which arithmetic mean is a valid aggregate result.
  ScalarSample first_value;
  // Scalar output sample #2 of the same quantity family as first_value.
  ScalarSample last_value;
} AlgoOut;

typedef void (*AlgoFn)(const Frame8u* frame, const AlgoParams* params,
                       AlgoOut* out);

void algo_mean_distance(const Frame8u* frame, const AlgoParams* params,
                        AlgoOut* out);
void algo_min_distance(const Frame8u* frame, const AlgoParams* params,
                       AlgoOut* out);
void algo_max_distance(const Frame8u* frame, const AlgoParams* params,
                       AlgoOut* out);
void algo_shoulder_angle(const Frame8u* frame, const AlgoParams* params,
                         AlgoOut* out);

typedef struct EdgeLines {
  double left_m;
  double left_b;
  double right_m;
  double right_b;
} EdgeLines;

typedef struct VialRefRois {
  int has_lr_band;
  RectU32 lr_band;
  int has_bottom_band;
  RectU32 bottom_band;
} VialRefRois;

void algo_set_edge_scratch(double* scratch_data, uint32_t scratch_cap);
int reference_find_vial(const Frame8u* frame,
                        uint32_t row_offset,
                        double* out_x, double* out_y,
                        VialRefRois* rois_out);

