#include "camera_runtime.h"
#include "app.h"

static void image_free(Image8u* img)
{
  if (!img || !img->data) return;
  free(img->data);
  img->data = NULL;
}

void camera_runtime_set_frame_view(const Image8u* image, uint32_t frame_h, uint32_t index, Image8u* dst)
{
  if (!image || !image->data || !dst) return;
  uint32_t y0 = index * frame_h;
  dst->width = image->width;
  dst->height = frame_h;
  dst->stride = image->stride;
  dst->data = image->data + y0 * image->stride;
}

uint32_t camera_runtime_get_visual_frame_index(const AppState* app, const CameraImageRuntime* ci)
{
  uint32_t frames = (ci && ci->frame_count > 0) ? (uint32_t)ci->frame_count : 1u;
  uint32_t idx = (app && app->visual_frame_index >= 0) ? (uint32_t)app->visual_frame_index : 0u;
  if (idx >= frames) idx = frames - 1u;
  return idx;
}

void camera_runtime_clear_frames(AppState* app, int cam_index)
{
  if (!app) return;
  app->cam_image[cam_index].frame_count = 0;
}

int camera_runtime_allocate_buffers(AppState* app, const CameraConfig* cfg, int cam_index)
{
  uint32_t frames = cfg->frames_per_image ? cfg->frames_per_image : 1;
  if (frames > MAX_FRAMES) frames = MAX_FRAMES;
  uint32_t frame_h = cfg->height ? cfg->height : 480;
  uint32_t width = cfg->width ? cfg->width : 640;
  uint32_t composed_h = frame_h * frames;

  CameraImageRuntime* ci = &app->cam_image[cam_index];
  Image8u* comp = &ci->image;
  comp->width = width;
  comp->height = composed_h;
  comp->stride = width;
  comp->data = (uint8_t*)malloc((size_t)composed_h * width);
  if (!comp->data) return 0;

  for (uint32_t f = 0; f < frames; ++f) {
    uint32_t y0 = f * frame_h;
    ci->frames[f].width = width;
    ci->frames[f].height = frame_h;
    ci->frames[f].stride = width;
    ci->frames[f].data = comp->data + y0 * width;
    ci->frames[f].index = f;
    ci->frames[f].total = frames;
    ci->frames[f].margin_left = 0;
    ci->frames[f].margin_right = 0;
    ci->frames[f].margin_top = 0;
    ci->frames[f].margin_bottom = 0;
  }
  for (uint32_t f = frames; f < MAX_FRAMES; ++f) {
    ci->frames[f].data = NULL;
    ci->frames[f].width = 0;
    ci->frames[f].height = 0;
    ci->frames[f].stride = 0;
    ci->frames[f].index = f;
    ci->frames[f].total = frames;
    ci->frames[f].margin_left = 0;
    ci->frames[f].margin_right = 0;
    ci->frames[f].margin_top = 0;
    ci->frames[f].margin_bottom = 0;
  }

  Image32u* disp = &app->display_frame[cam_index];
  disp->width = width;
  disp->height = frame_h;
  disp->stride = width * 4;
  disp->data = (uint8_t*)malloc((size_t)frame_h * disp->stride);
  if (!disp->data) return 0;

  ci->frame_count = (int)frames;
  ci->frame_height = frame_h;
  ci->last_acq_ms = 0.0;
  ci->last_frame_rate_fps = 0.0;
  ci->last_rpm = 0.0;
  app->render_frame_view[cam_index].data = NULL;
  return 1;
}

void camera_runtime_release_buffers(AppState* app, int cam_index)
{
  CameraImageRuntime* ci = &app->cam_image[cam_index];
  image_free(&ci->image);
  for (int f = 0; f < MAX_FRAMES; ++f) {
    ci->frames[f].data = NULL;
  }
  app->render_frame_view[cam_index].data = NULL;
  if (app->display_frame[cam_index].data) {
    free(app->display_frame[cam_index].data);
    app->display_frame[cam_index].data = NULL;
  }
  ci->frame_count = 0;
  ci->frame_height = 0;
  ci->last_acq_ms = 0.0;
  ci->last_frame_rate_fps = 0.0;
  ci->last_rpm = 0.0;
}

void camera_runtime_convert_to_bgra(const Image8u* src, Image32u* dst)
{
  if (!src || !src->data || !dst || !dst->data) return;
  uint32_t w = src->width;
  uint32_t h = src->height;
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* s = src->data + y * src->stride;
    uint8_t* d = dst->data + y * dst->stride;
    for (uint32_t x = 0; x < w; ++x) {
      uint8_t v = s[x];
      d[x * 4 + 0] = v; // B
      d[x * 4 + 1] = v; // G
      d[x * 4 + 2] = v; // R
      d[x * 4 + 3] = 255;
    }
  }
}
