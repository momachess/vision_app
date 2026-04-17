#include "camera.h"
#include "config.h"
#include "common.h"

#include <tiffio.h>

typedef struct CameraSim {
  wchar_t** files;
  size_t count;
  size_t index;
  CameraConfig cfg;
} CameraSim;

static int add_file(CameraSim* sim, const wchar_t* path)
{
  wchar_t* copy = _wcsdup(path);
  if (!copy) return 0;

  wchar_t** next = (wchar_t**)realloc(sim->files, (sim->count + 1) * sizeof(wchar_t*));
  if (!next) {
    free(copy);
    return 0;
  }

  sim->files = next;
  sim->files[sim->count++] = copy;
  return 1;
}

static void free_files(CameraSim* sim)
{
  for (size_t i = 0; i < sim->count; ++i) {
    free(sim->files[i]);
  }
  free(sim->files);
  sim->files = NULL;
  sim->count = 0;
  sim->index = 0;
}

static int wchar_to_utf8(const wchar_t* w, char* out, int out_size)
{
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, out_size, NULL, NULL);
  return (n > 0) ? 1 : 0;
}

// Load 8-bit grayscale TIFF using libtiff.
static int libtiff_load_tiff_into(const wchar_t* path, Image8u* img)
{
  if (!path || !img) return 0;
  if (!img->data || img->width == 0 || img->height == 0) return 0;

  char utf8[1024];
  if (!wchar_to_utf8(path, utf8, (int)sizeof(utf8))) {
    return 0;
  }

  TIFF* tif = TIFFOpen(utf8, "r");
  if (!tif) return 0;

  uint32_t w = 0, h = 0;
  uint16_t spp = 0, bps = 0, photo = 0;

  TIFFGetField(tif, TIFFTAG_IMAGEWIDTH, &w);
  TIFFGetField(tif, TIFFTAG_IMAGELENGTH, &h);
  TIFFGetField(tif, TIFFTAG_SAMPLESPERPIXEL, &spp);
  TIFFGetField(tif, TIFFTAG_BITSPERSAMPLE, &bps);
  TIFFGetField(tif, TIFFTAG_PHOTOMETRIC, &photo);

  if (w == 0 || h == 0 || bps != 8 || spp != 1) {
    TIFFClose(tif);
    return 0;
  }

  if (w != img->width || h != img->height) {
    TIFFClose(tif);
    return 0;
  }

  for (uint32_t y = 0; y < h; ++y) {
    uint8_t* row = img->data + y * img->stride;
    if (TIFFReadScanline(tif, row, y, 0) < 0) {
      free(img->data);
      img->data = NULL;
      TIFFClose(tif);
      return 0;
    }
  }

  TIFFClose(tif);
  return 1;
}

static int copy_frame0(const Image8u* src, uint32_t frame_h, Image8u* dst)
{
  if (!src || !src->data || !dst || frame_h == 0) return 0;
  if (src->height < frame_h) return 0;

  dst->width = src->width;
  dst->height = frame_h;
  dst->stride = src->stride;
  size_t size = (size_t)frame_h * src->stride;
  dst->data = (uint8_t*)malloc(size);
  if (!dst->data) return 0;
  memcpy(dst->data, src->data, size);
  return 1;
}

static void generate_synthetic(Image8u* img, const CameraConfig* cfg)
{
  if (!img || !img->data) return;
  const uint32_t w = img->width;
  const uint32_t h = img->height;

  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      uint8_t v = (uint8_t)((x + y) % 256);
      img->data[y * img->stride + x] = v;
    }
  }

  // Bright rectangle in frame 0 simulating a measured part
  uint32_t x0 = w / 3;
  uint32_t x1 = (w * 2) / 3;
  uint32_t frame_h = cfg && cfg->height ? cfg->height : h;
  uint32_t y0 = frame_h / 2 - (frame_h / 12);
  uint32_t y1 = frame_h / 2 + (frame_h / 12);
  for (uint32_t y = y0; y < y1; ++y) {
    for (uint32_t x = x0; x < x1; ++x) {
      img->data[y * img->stride + x] = 200;
    }
  }
}

static int camera_open_impl(CameraHandle* cam, const CameraConfig* cfg)
{
  if (!cam || !cfg) return 0;

  CameraSim* sim = (CameraSim*)calloc(1, sizeof(CameraSim));
  if (!sim) return 0;

  sim->cfg = *cfg;

  wchar_t search[512];
  _snwprintf_s(search, sizeof(search) / sizeof(wchar_t), _TRUNCATE, L"%s\\*.tif", cfg->folder);

  WIN32_FIND_DATAW ffd;
  HANDLE h = FindFirstFileW(search, &ffd);
  if (h == INVALID_HANDLE_VALUE) {
    log_error(L"No .tif files found for camera simulation");
  } else {
    do {
      if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        wchar_t full[512];
        _snwprintf_s(full, sizeof(full) / sizeof(wchar_t), _TRUNCATE, L"%s\\%s", cfg->folder, ffd.cFileName);
        add_file(sim, full);
      }
    } while (FindNextFileW(h, &ffd));
    FindClose(h);
  }

  cam->impl = sim;
  return 1;
}

static int camera_acquire_impl(CameraHandle* cam, Image8u* out, Image8u* frame0)
{
  if (!cam || !out) return 0;
  CameraSim* sim = (CameraSim*)cam->impl;
  if (!sim) return 0;
  if (!out->data || out->width == 0 || out->height == 0) return 0;

  if (frame0) memset(frame0, 0, sizeof(*frame0));

  uint32_t frames = sim->cfg.frames_per_image ? sim->cfg.frames_per_image : 1;
  if (sim->count > 0) {
    const wchar_t* path = sim->files[sim->index++ % sim->count];
    if (!libtiff_load_tiff_into(path, out)) {
      log_error(L"libtiff load failed; generating synthetic image");
      generate_synthetic(out, &sim->cfg);
    }
  } else {
    generate_synthetic(out, &sim->cfg);
  }

  // Determine frame height for splitting frame 0
  uint32_t frame_h = sim->cfg.height ? sim->cfg.height : out->height;
  if (frames > 0 && out->height == frame_h * frames) {
    // use configured frame height
  } else if (frames > 0 && out->height % frames == 0) {
    frame_h = out->height / frames;
  } else {
    frame_h = out->height;
  }

  if (frame0) {
    if (!copy_frame0(out, frame_h, frame0)) {
      return 0;
    }
  }

  return 1;
}

static void camera_close_impl(CameraHandle* cam)
{
  if (!cam || !cam->impl) return;
  CameraSim* sim = (CameraSim*)cam->impl;
  free_files(sim);
  free(sim);
  cam->impl = NULL;
}

const CameraApi* camera_sim_api(void)
{
  static const CameraApi api = {
    camera_open_impl,
    camera_acquire_impl,
    camera_close_impl
  };
  return &api;
}

