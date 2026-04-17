#pragma once

#include "log.h"

#ifndef WSTR_COPY
#define WSTR_COPY(dst, src) \
  _snwprintf_s((dst), (sizeof(dst) / sizeof((dst)[0])), _TRUNCATE, L"%ls", ((src) ? (src) : L""))
#endif

static inline int clamp_int(int value, int min_value, int max_value)
{
  if (value < min_value) return min_value;
  if (value > max_value) return max_value;
  return value;
}

// Image container
typedef struct Image8u {
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint8_t* data;
} Image8u;

typedef struct Frame8u {
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint8_t* data;
  uint32_t index;
  uint32_t total;
  uint32_t margin_left;
  uint32_t margin_right;
  uint32_t margin_top;
  uint32_t margin_bottom;
} Frame8u;

typedef struct Image32u {
  uint32_t width;
  uint32_t height;
  uint32_t stride;
  uint8_t* data;
} Image32u;

typedef struct RectU32 {
  uint32_t x;
  uint32_t y;
  uint32_t w;
  uint32_t h;
} RectU32;

typedef struct RoiSample {
  int has;
  RectU32 value;
} RoiSample;

typedef struct ScalarSample {
  int has;
  double value;
} ScalarSample;

typedef struct RectI32 {
  int32_t x;
  int32_t y;
  int32_t w;
  int32_t h;
} RectI32;

typedef struct CameraConfig {
  wchar_t serial[64];
  uint32_t width;
  uint32_t height;
  uint32_t frames_per_image;
  wchar_t folder[260];
} CameraConfig;
