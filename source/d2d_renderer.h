#pragma once

#include "common.h"

#include <d2d1.h>

typedef struct D2DRenderContext D2DRenderContext;

typedef enum D2DRenderBrush {
  D2D_RENDER_BRUSH_BG = 0,
  D2D_RENDER_BRUSH_FG,
  D2D_RENDER_BRUSH_PASS,
  D2D_RENDER_BRUSH_FAIL,
  D2D_RENDER_BRUSH_BLUE,
  D2D_RENDER_BRUSH_ORANGE,
  D2D_RENDER_BRUSH_CYAN,
  D2D_RENDER_BRUSH_GOLD,
  D2D_RENDER_BRUSH_LIMIT,
  D2D_RENDER_BRUSH_COUNT
} D2DRenderBrush;

int d2d_render_create(D2DRenderContext** out_ctx, HWND hwnd);
void d2d_render_destroy(D2DRenderContext** ctx);
void d2d_render_resize(D2DRenderContext* ctx, UINT width, UINT height);
int d2d_render_begin_frame(D2DRenderContext* ctx, float clear_r, float clear_g, float clear_b, float clear_a);
HRESULT d2d_render_end_frame(D2DRenderContext* ctx);
void d2d_render_get_size(D2DRenderContext* ctx, float* out_width, float* out_height);
ID2D1Brush* d2d_render_get_brush(D2DRenderContext* ctx, D2DRenderBrush brush);

void d2d_render_draw_text_line(D2DRenderContext* ctx, float x, float* y, const wchar_t* text, ID2D1Brush* brush);
void d2d_render_draw_text_block(D2DRenderContext* ctx, float x, float y, float w, float h, const wchar_t* text, ID2D1Brush* brush);
void d2d_render_draw_rect(D2DRenderContext* ctx, float x, float y, float w, float h, ID2D1Brush* brush, float stroke_width);
void d2d_render_fill_rect(D2DRenderContext* ctx, float x, float y, float w, float h, ID2D1Brush* brush);
void d2d_render_draw_line(D2DRenderContext* ctx, float x0, float y0, float x1, float y1, ID2D1Brush* brush, float stroke_width);
void d2d_render_draw_rounded_rect(D2DRenderContext* ctx, float x, float y, float w, float h, float radius_x, float radius_y, ID2D1Brush* brush, float stroke_width);
void d2d_render_draw_ellipse(D2DRenderContext* ctx, float cx, float cy, float rx, float ry, ID2D1Brush* brush, float stroke_width);
void d2d_render_push_clip(D2DRenderContext* ctx, float x, float y, float w, float h);
void d2d_render_pop_clip(D2DRenderContext* ctx);
void d2d_render_draw_bgra_image(D2DRenderContext* ctx, const Image32u* img, float x, float y, float w, float h);
