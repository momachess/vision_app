#pragma once

typedef struct AppState AppState;

typedef struct D2DRenderContext RenderState;

int render_init(AppState* app, HWND hwnd);
void render_shutdown(AppState* app);
void render_resize(AppState* app, UINT width, UINT height);
void app_on_paint(AppState* app, HDC hdc);
