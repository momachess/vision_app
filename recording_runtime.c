#include "recording_runtime.h"

#include "app.h"

#include <string.h>
#include <tiffio.h>

static int wchar_to_utf8(const wchar_t* w, char* out, int out_size)
{
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, out_size, NULL, NULL);
  return (n > 0) ? 1 : 0;
}

static int write_image_tiff_uncompressed(const Image8u* img, const wchar_t* path)
{
  char utf8[1024];
  TIFF* tif = NULL;
  if (!img || !img->data || !path) return 0;
  if (!wchar_to_utf8(path, utf8, (int)sizeof(utf8))) return 0;

  tif = TIFFOpen(utf8, "w");
  if (!tif) return 0;

  TIFFSetField(tif, TIFFTAG_IMAGEWIDTH, img->width);
  TIFFSetField(tif, TIFFTAG_IMAGELENGTH, img->height);
  TIFFSetField(tif, TIFFTAG_SAMPLESPERPIXEL, 1);
  TIFFSetField(tif, TIFFTAG_BITSPERSAMPLE, 8);
  TIFFSetField(tif, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT);
  TIFFSetField(tif, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
  TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK);
  TIFFSetField(tif, TIFFTAG_COMPRESSION, COMPRESSION_NONE);
  TIFFSetField(tif, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize(tif, 0));

  for (uint32_t y = 0; y < img->height; ++y) {
    uint8_t* row = (uint8_t*)(img->data + y * img->stride);
    if (TIFFWriteScanline(tif, row, y, 0) < 0) {
      TIFFClose(tif);
      return 0;
    }
  }

  if (TIFFWriteDirectory(tif) != 1) {
    TIFFClose(tif);
    return 0;
  }

  TIFFClose(tif);
  return 1;
}

static void recording_ring_reset_locked(AppState* app)
{
  if (!app) return;
  app->record_ring_head = 0;
  app->record_ring_tail = 0;
  app->record_ring_count = 0;
  app->record_ring_dropped = 0;
}

static void recording_ring_free_buffers_locked(AppState* app)
{
  if (!app) return;
  for (int s = 0; s < RECORD_RING_CAP; ++s) {
    for (int c = 0; c < MAX_CAMERAS; ++c) {
      if (app->record_ring[s].cam_data[c]) {
        free(app->record_ring[s].cam_data[c]);
        app->record_ring[s].cam_data[c] = NULL;
      }
    }
    app->record_ring[s].cycle_index = 0;
  }
  for (int c = 0; c < MAX_CAMERAS; ++c) {
    app->record_cam_bytes[c] = 0;
  }
  recording_ring_reset_locked(app);
}

static int recording_ring_alloc_buffers_locked(AppState* app, int cam_count, const size_t* cam_bytes)
{
  if (!app || !cam_bytes) return 0;
  recording_ring_free_buffers_locked(app);
  for (int c = 0; c < cam_count && c < MAX_CAMERAS; ++c) {
    app->record_cam_bytes[c] = cam_bytes[c];
  }
  for (int s = 0; s < RECORD_RING_CAP; ++s) {
    for (int c = 0; c < cam_count && c < MAX_CAMERAS; ++c) {
      size_t n = app->record_cam_bytes[c];
      if (n == 0) continue;
      app->record_ring[s].cam_data[c] = (uint8_t*)malloc(n);
      if (!app->record_ring[s].cam_data[c]) {
        recording_ring_free_buffers_locked(app);
        return 0;
      }
    }
  }
  return 1;
}

static void recording_drain_queue(AppState* app, const wchar_t* base_dir)
{
  if (!app || !base_dir || base_dir[0] == L'\0') return;

  for (;;) {
    int slot_index = -1;
    uint64_t seq = 0;
    Image8u cam_img[MAX_CAMERAS] = {0};

    EnterCriticalSection(&app->record_lock);
    if (app->record_ring_count <= 0) {
      if (app->record_data_event) ResetEvent(app->record_data_event);
      LeaveCriticalSection(&app->record_lock);
      break;
    }
    slot_index = app->record_ring_tail;
    seq = app->record_ring[slot_index].cycle_index;
    for (int c = 0; c < app->camera_count && c < MAX_CAMERAS; ++c) {
      if (!app->record_ring[slot_index].cam_data[c] || app->record_cam_bytes[c] == 0) continue;
      cam_img[c].data = app->record_ring[slot_index].cam_data[c];
      cam_img[c].width = app->cam_image[c].image.width;
      cam_img[c].height = app->cam_image[c].image.height;
      cam_img[c].stride = app->cam_image[c].image.stride;
    }
    LeaveCriticalSection(&app->record_lock);

    for (int c = 0; c < app->camera_count && c < MAX_CAMERAS; ++c) {
      wchar_t file_path[MAX_PATH] = {0};
      if (!cam_img[c].data || cam_img[c].width == 0 || cam_img[c].height == 0) continue;
      _snwprintf_s(file_path, sizeof(file_path) / sizeof(wchar_t), _TRUNCATE,
                   L"%s\\cycle_%06llu_cam%d.tif",
                   base_dir,
                   (unsigned long long)seq,
                   c + 1);
      (void)write_image_tiff_uncompressed(&cam_img[c], file_path);
    }

    EnterCriticalSection(&app->record_lock);
    if (app->record_ring_count > 0 && app->record_ring_tail == slot_index) {
      app->record_ring_tail = (app->record_ring_tail + 1) % RECORD_RING_CAP;
      app->record_ring_count -= 1;
    }
    LeaveCriticalSection(&app->record_lock);
  }
}

static DWORD WINAPI recording_thread_proc(LPVOID param)
{
  AppState* app = (AppState*)param;
  wchar_t base_dir[MAX_PATH] = {0};
  HANDLE waits[2] = {0};
  if (!app) return 0;

  EnterCriticalSection(&app->status_lock);
  _snwprintf_s(base_dir, sizeof(base_dir) / sizeof(wchar_t), _TRUNCATE, L"%s", app->record_images_dir);
  LeaveCriticalSection(&app->status_lock);

  waits[0] = app->record_stop_event;
  waits[1] = app->record_data_event;
  for (;;) {
    DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    if (wr == WAIT_OBJECT_0) {
      recording_drain_queue(app, base_dir);
      break;
    }
    if (wr == WAIT_OBJECT_0 + 1) {
      recording_drain_queue(app, base_dir);
      continue;
    }
    break;
  }

  return 0;
}

void recording_runtime_reset_state(AppState* app)
{
  if (!app) return;
  app->record_images_enabled = 0;
  app->record_images_cycle_index = 0;
  app->record_images_dir[0] = L'\0';
  app->record_thread = NULL;
  app->record_stop_event = NULL;
  app->record_data_event = NULL;
  EnterCriticalSection(&app->record_lock);
  recording_ring_reset_locked(app);
  LeaveCriticalSection(&app->record_lock);
}

int recording_runtime_set_enabled(AppState* app, int enabled)
{
  HANDLE thread = NULL;
  HANDLE stop_event = NULL;
  HANDLE data_event = NULL;
  if (!app) return 0;

  if (enabled) {
    size_t cam_bytes[MAX_CAMERAS] = {0};
    int cam_count = 0;
    SYSTEMTIME st = {0};
    wchar_t session_dir[MAX_PATH] = {0};
    CreateDirectoryW(L"recordings", NULL);
    GetLocalTime(&st);
    _snwprintf_s(session_dir, sizeof(session_dir) / sizeof(wchar_t), _TRUNCATE,
                 L"recordings\\%04u%02u%02u_%02u%02u%02u_%03u",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    if (!CreateDirectoryW(session_dir, NULL)) {
      DWORD e = GetLastError();
      if (e != ERROR_ALREADY_EXISTS) {
        return 0;
      }
    }

    EnterCriticalSection(&app->status_lock);
    if (app->record_images_enabled) {
      LeaveCriticalSection(&app->status_lock);
      return 1;
    }
    cam_count = clamp_int(app->camera_count, 0, MAX_CAMERAS);
    for (int c = 0; c < cam_count; ++c) {
      cam_bytes[c] = (size_t)app->cam_image[c].image.stride * (size_t)app->cam_image[c].image.height;
    }
    LeaveCriticalSection(&app->status_lock);

    stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    data_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stop_event || !data_event) {
      if (stop_event) CloseHandle(stop_event);
      if (data_event) CloseHandle(data_event);
      return 0;
    }

    EnterCriticalSection(&app->record_lock);
    if (!recording_ring_alloc_buffers_locked(app, cam_count, cam_bytes)) {
      LeaveCriticalSection(&app->record_lock);
      CloseHandle(stop_event);
      CloseHandle(data_event);
      return 0;
    }
    LeaveCriticalSection(&app->record_lock);

    EnterCriticalSection(&app->status_lock);
    app->record_stop_event = stop_event;
    app->record_data_event = data_event;
    LeaveCriticalSection(&app->status_lock);

    thread = CreateThread(NULL, 0, recording_thread_proc, app, 0, NULL);
    if (!thread) {
      EnterCriticalSection(&app->record_lock);
      recording_ring_free_buffers_locked(app);
      LeaveCriticalSection(&app->record_lock);
      EnterCriticalSection(&app->status_lock);
      app->record_stop_event = NULL;
      app->record_data_event = NULL;
      LeaveCriticalSection(&app->status_lock);
      CloseHandle(stop_event);
      CloseHandle(data_event);
      return 0;
    }

    EnterCriticalSection(&app->status_lock);
    app->record_images_enabled = 1;
    app->record_images_cycle_index = 0;
    _snwprintf_s(app->record_images_dir, sizeof(app->record_images_dir) / sizeof(wchar_t), _TRUNCATE, L"%s", session_dir);
    app->record_thread = thread;
    LeaveCriticalSection(&app->status_lock);
    return 1;
  }

  EnterCriticalSection(&app->status_lock);
  if (!app->record_images_enabled && !app->record_thread) {
    LeaveCriticalSection(&app->status_lock);
    return 1;
  }
  app->record_images_enabled = 0;
  thread = app->record_thread;
  stop_event = app->record_stop_event;
  data_event = app->record_data_event;
  app->record_thread = NULL;
  app->record_stop_event = NULL;
  app->record_data_event = NULL;
  LeaveCriticalSection(&app->status_lock);

  if (stop_event) SetEvent(stop_event);
  if (thread) {
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
  }
  if (stop_event) CloseHandle(stop_event);
  if (data_event) CloseHandle(data_event);
  EnterCriticalSection(&app->record_lock);
  recording_ring_free_buffers_locked(app);
  LeaveCriticalSection(&app->record_lock);
  return 1;
}

int recording_runtime_is_enabled(const AppState* app)
{
  int enabled = 0;
  AppState* mutable_app = (AppState*)app;
  if (!mutable_app) return 0;
  EnterCriticalSection(&mutable_app->status_lock);
  enabled = mutable_app->record_images_enabled;
  LeaveCriticalSection(&mutable_app->status_lock);
  return enabled;
}

void recording_runtime_enqueue_cycle(AppState* app)
{
  int enabled = 0;
  uint64_t seq = 0;
  int cam_count = 0;
  Image8u src[MAX_CAMERAS] = {0};
  int slot_index = 0;

  if (!app) return;

  EnterCriticalSection(&app->status_lock);
  enabled = app->record_images_enabled;
  if (enabled) {
    seq = app->record_images_cycle_index++;
    cam_count = clamp_int(app->camera_count, 0, MAX_CAMERAS);
    for (int i = 0; i < cam_count; ++i) {
      src[i] = app->cam_image[i].image;
    }
  }
  LeaveCriticalSection(&app->status_lock);

  if (!enabled || cam_count <= 0) return;

  EnterCriticalSection(&app->record_lock);
  if (app->record_ring_count >= RECORD_RING_CAP) {
    app->record_ring_dropped += 1;
    LeaveCriticalSection(&app->record_lock);
    return;
  }
  slot_index = app->record_ring_head;
  app->record_ring[slot_index].cycle_index = seq;
  for (int i = 0; i < cam_count; ++i) {
    size_t n = app->record_cam_bytes[i];
    if (!app->record_ring[slot_index].cam_data[i] || !src[i].data || n == 0) continue;
    memcpy(app->record_ring[slot_index].cam_data[i], src[i].data, n);
  }
  app->record_ring_head = (app->record_ring_head + 1) % RECORD_RING_CAP;
  app->record_ring_count += 1;
  if (app->record_data_event) SetEvent(app->record_data_event);
  LeaveCriticalSection(&app->record_lock);
}
