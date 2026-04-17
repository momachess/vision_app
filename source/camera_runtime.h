#pragma once

#include "common.h"
#include "config_runtime.h"

typedef struct CameraImageRuntime {
  Image8u image;
  Frame8u frames[MAX_FRAMES]; // initialized once; each frame points into image buffer
  int frame_count;
  uint32_t frame_height;
  double last_acq_ms;
  double last_frame_rate_fps;
  double last_rpm;
} CameraImageRuntime;

typedef struct AppState AppState;

void camera_runtime_set_frame_view(const Image8u* image, uint32_t frame_h, uint32_t index, Image8u* dst);
uint32_t camera_runtime_get_visual_frame_index(const AppState* app, const CameraImageRuntime* ci);
void camera_runtime_clear_frames(AppState* app, int cam_index);
int camera_runtime_allocate_buffers(AppState* app, const CameraConfig* cfg, int cam_index);
void camera_runtime_release_buffers(AppState* app, int cam_index);
void camera_runtime_convert_to_bgra(const Image8u* src, Image32u* dst);
