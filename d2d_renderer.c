#include "d2d_renderer.h"

#include <dwrite.h>
#include <dxgiformat.h>
#include <stdlib.h>
#include <wchar.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

#define SAFE_RELEASE(p) do { if ((p) != NULL) { (p)->Release(); (p) = NULL; } } while (0)

typedef struct D2DRenderContext {
  HWND hwnd;
  ID2D1Factory* d2d_factory;
  ID2D1HwndRenderTarget* rt;
  IDWriteFactory* dwrite_factory;
  IDWriteTextFormat* text_normal;
  IDWriteTextFormat* text_title;
  ID2D1SolidColorBrush* brushes[D2D_RENDER_BRUSH_COUNT];
  ID2D1Bitmap* upload_bitmap;
  UINT upload_bitmap_width;
  UINT upload_bitmap_height;
} D2DRenderContext;

static void d2d_release_target_dependent(D2DRenderContext* ctx)
{
  if (!ctx) return;
  for (int i = 0; i < D2D_RENDER_BRUSH_COUNT; ++i) {
    SAFE_RELEASE(ctx->brushes[i]);
  }
  SAFE_RELEASE(ctx->upload_bitmap);
  ctx->upload_bitmap_width = 0;
  ctx->upload_bitmap_height = 0;
  SAFE_RELEASE(ctx->rt);
}

static HRESULT d2d_create_target(D2DRenderContext* ctx)
{
  if (!ctx || !ctx->d2d_factory || !ctx->hwnd) return E_FAIL;
  RECT rc = {0};
  GetClientRect(ctx->hwnd, &rc);
  UINT w = (UINT)((rc.right > rc.left) ? (rc.right - rc.left) : 1);
  UINT h = (UINT)((rc.bottom > rc.top) ? (rc.bottom - rc.top) : 1);

  D2D1_RENDER_TARGET_PROPERTIES p = {0};
  p.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
  p.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
  p.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
  p.dpiX = 96.0f;
  p.dpiY = 96.0f;
  p.usage = D2D1_RENDER_TARGET_USAGE_NONE;
  p.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;

  D2D1_HWND_RENDER_TARGET_PROPERTIES hp = {0};
  hp.hwnd = ctx->hwnd;
  hp.pixelSize.width = w;
  hp.pixelSize.height = h;
  hp.presentOptions = D2D1_PRESENT_OPTIONS_IMMEDIATELY;

  HRESULT hr = ctx->d2d_factory->CreateHwndRenderTarget(&p, &hp, &ctx->rt);
  if (FAILED(hr)) return hr;

  const D2D1_COLOR_F colors[D2D_RENDER_BRUSH_COUNT] = {
    {0.08f, 0.09f, 0.11f, 1.0f},
    {0.50f, 0.53f, 0.56f, 1.0f},
    {0.30f, 0.88f, 0.45f, 1.0f},
    {0.98f, 0.35f, 0.35f, 1.0f},
    {0.36f, 0.63f, 1.00f, 1.0f},
    {1.00f, 0.66f, 0.24f, 1.0f},
    {0.34f, 0.87f, 0.95f, 1.0f},
    {1.00f, 0.86f, 0.35f, 1.0f},
    {1.00f, 0.42f, 0.42f, 1.0f}
  };

  for (int i = 0; i < D2D_RENDER_BRUSH_COUNT && SUCCEEDED(hr); ++i) {
    hr = ctx->rt->CreateSolidColorBrush(&colors[i], NULL, &ctx->brushes[i]);
  }

  if (FAILED(hr)) {
    d2d_release_target_dependent(ctx);
  }
  return hr;
}

int d2d_render_create(D2DRenderContext** out_ctx, HWND hwnd)
{
  if (!out_ctx || !hwnd) return 0;

  D2DRenderContext* ctx = (D2DRenderContext*)calloc(1, sizeof(D2DRenderContext));
  if (!ctx) return 0;

  ctx->hwnd = hwnd;

  HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &ctx->d2d_factory);
  if (FAILED(hr)) {
    d2d_render_destroy(&ctx);
    return 0;
  }

  hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(ctx->dwrite_factory), (IUnknown**)&ctx->dwrite_factory);
  if (FAILED(hr)) {
    d2d_render_destroy(&ctx);
    return 0;
  }

  hr = ctx->dwrite_factory->CreateTextFormat(L"Segoe UI", NULL, DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             14.0f, L"en-US", &ctx->text_normal);
  if (FAILED(hr)) {
    d2d_render_destroy(&ctx);
    return 0;
  }

  hr = ctx->dwrite_factory->CreateTextFormat(L"Segoe UI", NULL, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             18.0f, L"en-US", &ctx->text_title);
  if (FAILED(hr)) {
    d2d_render_destroy(&ctx);
    return 0;
  }

  if (FAILED(d2d_create_target(ctx))) {
    d2d_render_destroy(&ctx);
    return 0;
  }

  *out_ctx = ctx;
  return 1;
}

void d2d_render_destroy(D2DRenderContext** ctx)
{
  if (!ctx || !*ctx) return;
  D2DRenderContext* s = *ctx;

  d2d_release_target_dependent(s);
  SAFE_RELEASE(s->text_normal);
  SAFE_RELEASE(s->text_title);
  SAFE_RELEASE(s->dwrite_factory);
  SAFE_RELEASE(s->d2d_factory);
  s->hwnd = NULL;
  free(s);
  *ctx = NULL;
}

void d2d_render_resize(D2DRenderContext* ctx, UINT width, UINT height)
{
  if (!ctx || !ctx->rt) return;
  D2D1_SIZE_U s;
  s.width = width ? width : 1;
  s.height = height ? height : 1;
  if (FAILED(ctx->rt->Resize(&s))) {
    d2d_release_target_dependent(ctx);
  }
}

int d2d_render_begin_frame(D2DRenderContext* ctx, float clear_r, float clear_g, float clear_b, float clear_a)
{
  if (!ctx) return 0;
  if (!ctx->rt && FAILED(d2d_create_target(ctx))) return 0;

  D2D1_COLOR_F clear = {clear_r, clear_g, clear_b, clear_a};
  ctx->rt->BeginDraw();
  ctx->rt->Clear(&clear);
  return 1;
}

HRESULT d2d_render_end_frame(D2DRenderContext* ctx)
{
  if (!ctx || !ctx->rt) return E_FAIL;
  HRESULT hr = ctx->rt->EndDraw(NULL, NULL);
  if (hr == D2DERR_RECREATE_TARGET) {
    d2d_release_target_dependent(ctx);
  }
  return hr;
}

void d2d_render_get_size(D2DRenderContext* ctx, float* out_width, float* out_height)
{
  float width = 0.0f;
  float height = 0.0f;
  if (ctx && ctx->rt) {
    D2D1_SIZE_F sz = ctx->rt->GetSize();
    width = sz.width;
    height = sz.height;
  }
  if (out_width) *out_width = width;
  if (out_height) *out_height = height;
}

ID2D1Brush* d2d_render_get_brush(D2DRenderContext* ctx, D2DRenderBrush brush)
{
  if (!ctx || brush < 0 || brush >= D2D_RENDER_BRUSH_COUNT) return NULL;
  return (ID2D1Brush*)ctx->brushes[brush];
}

void d2d_render_draw_text_line(D2DRenderContext* ctx, float x, float* y, const wchar_t* text, ID2D1Brush* brush)
{
  if (!ctx || !ctx->rt || !ctx->text_normal || !y || !text || !brush) return;
  D2D1_RECT_F r = {x, *y, x + 2000.0f, *y + 20.0f};
  ctx->rt->DrawText(text, (UINT32)wcslen(text), ctx->text_normal, &r, brush,
                    D2D1_DRAW_TEXT_OPTIONS_CLIP, DWRITE_MEASURING_MODE_NATURAL);
  *y += 20.0f;
}

void d2d_render_draw_text_block(D2DRenderContext* ctx, float x, float y, float w, float h, const wchar_t* text, ID2D1Brush* brush)
{
  if (!ctx || !ctx->rt || !ctx->text_normal || !text || !brush) return;
  D2D1_RECT_F r = {x, y, x + w, y + h};
  ctx->rt->DrawText(text, (UINT32)wcslen(text), ctx->text_normal, &r, brush,
                    D2D1_DRAW_TEXT_OPTIONS_CLIP, DWRITE_MEASURING_MODE_NATURAL);
}

void d2d_render_draw_rect(D2DRenderContext* ctx, float x, float y, float w, float h, ID2D1Brush* brush, float stroke_width)
{
  if (!ctx || !ctx->rt || !brush) return;
  D2D1_RECT_F r = {x, y, x + w, y + h};
  ctx->rt->DrawRectangle(&r, brush, stroke_width, NULL);
}

void d2d_render_fill_rect(D2DRenderContext* ctx, float x, float y, float w, float h, ID2D1Brush* brush)
{
  if (!ctx || !ctx->rt || !brush) return;
  D2D1_RECT_F r = {x, y, x + w, y + h};
  ctx->rt->FillRectangle(&r, brush);
}

void d2d_render_draw_line(D2DRenderContext* ctx, float x0, float y0, float x1, float y1, ID2D1Brush* brush, float stroke_width)
{
  if (!ctx || !ctx->rt || !brush) return;
  D2D1_POINT_2F p0 = {x0, y0};
  D2D1_POINT_2F p1 = {x1, y1};
  ctx->rt->DrawLine(p0, p1, brush, stroke_width, NULL);
}

void d2d_render_draw_rounded_rect(D2DRenderContext* ctx, float x, float y, float w, float h, float radius_x, float radius_y, ID2D1Brush* brush, float stroke_width)
{
  if (!ctx || !ctx->rt || !brush) return;
  D2D1_ROUNDED_RECT rr = {{x, y, x + w, y + h}, radius_x, radius_y};
  ctx->rt->DrawRoundedRectangle(&rr, brush, stroke_width, NULL);
}

void d2d_render_draw_ellipse(D2DRenderContext* ctx, float cx, float cy, float rx, float ry, ID2D1Brush* brush, float stroke_width)
{
  if (!ctx || !ctx->rt || !brush) return;
  D2D1_ELLIPSE e = {{cx, cy}, rx, ry};
  ctx->rt->DrawEllipse(&e, brush, stroke_width, NULL);
}

void d2d_render_push_clip(D2DRenderContext* ctx, float x, float y, float w, float h)
{
  if (!ctx || !ctx->rt) return;
  D2D1_RECT_F clip = {x, y, x + w, y + h};
  ctx->rt->PushAxisAlignedClip(&clip, D2D1_ANTIALIAS_MODE_ALIASED);
}

void d2d_render_pop_clip(D2DRenderContext* ctx)
{
  if (!ctx || !ctx->rt) return;
  ctx->rt->PopAxisAlignedClip();
}

void d2d_render_draw_bgra_image(D2DRenderContext* ctx, const Image32u* img, float x, float y, float w, float h)
{
  if (!ctx || !ctx->rt || !img || !img->data || img->width == 0 || img->height == 0) return;

  const int need_new_bitmap =
      (ctx->upload_bitmap == NULL) ||
      (ctx->upload_bitmap_width != img->width) ||
      (ctx->upload_bitmap_height != img->height);

  if (need_new_bitmap) {
    SAFE_RELEASE(ctx->upload_bitmap);
    D2D1_SIZE_U sz = {img->width, img->height};
    D2D1_BITMAP_PROPERTIES bp = {};
    bp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    bp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    bp.dpiX = 96.0f;
    bp.dpiY = 96.0f;
    if (FAILED(ctx->rt->CreateBitmap(sz, NULL, 0, &bp, &ctx->upload_bitmap))) {
      ctx->upload_bitmap_width = 0;
      ctx->upload_bitmap_height = 0;
      return;
    }
    ctx->upload_bitmap_width = img->width;
    ctx->upload_bitmap_height = img->height;
  }

  if (!ctx->upload_bitmap) return;
  if (FAILED(ctx->upload_bitmap->CopyFromMemory(NULL, img->data, img->stride))) return;

  D2D1_RECT_F dst = {x, y, x + w, y + h};
  ctx->rt->DrawBitmap(ctx->upload_bitmap, &dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL);
}
