#pragma once
#include "common.h"
#include "config_runtime.h"
#include "recipe_runtime.h"
#include "batch.h"
#include "batch_certificate.h"
#include "shift.h"
#include "shift_report.h"
#include "render.h"
#include "supervisor_runtime.h"
#include "verification_runtime.h"
#include "camera_runtime.h"
#include "app_gauge.h"
#include "app_cycle_snapshot.h"

#define APP_MSG_CALIBRATION_PROMPT (WM_APP + 101)

typedef enum ChartViewMode {
  CHART_VIEW_TREND = 0,
  CHART_VIEW_FRAMES = 1
} ChartViewMode;

typedef enum AppWorkMode {
  APP_MODE_INSPECTION = 0,
  APP_MODE_EDIT = 1
} AppWorkMode;

typedef enum InspectionExecMode {
  INSPECTION_EXEC_NORMAL = 0,
  INSPECTION_EXEC_CALIBRATION = 1,
  INSPECTION_EXEC_VERIFICATION = 2
} InspectionExecMode;

typedef struct AppConfig {
  ConfigInfo config;
  RecipeInfo recipe;
} AppConfig;

#ifndef RECORD_RING_CAP
#define RECORD_RING_CAP 8
#endif

typedef struct RecordingRingSlot {
  uint64_t cycle_index;
  uint8_t* cam_data[MAX_CAMERAS];
} RecordingRingSlot;

typedef struct CalibrationRuntimeState {
  int supervisor_index;
  int raw_valid;
  double raw_px;
  int prompt_pending;
  int prompt_showing;
} CalibrationRuntimeState;

typedef struct AppSupervisorCameraBinding {
  int supervisor_index;
  int camera_index;
  CameraConfig* camera_cfg;
  CameraImageRuntime* camera_image;
  Image8u* render_frame_view;
  Image32u* display_frame;
} AppSupervisorCameraBinding;

extern AppConfig g_cfg;

typedef struct AppState {
  // OS and worker lifecycle
  HWND hwnd;
  HANDLE stop_event;
  HANDLE worker_thread;
  int running;

  // Global counters and cycle timings
  int camera_count;
  uint64_t total_cycles;
  uint64_t total_pass;
  uint64_t total_fail;
  double last_cycle_elapsed_ms;
  double avg_cycle_elapsed_ms;
  double last_part_interval_ms;
  int record_images_enabled;
  uint64_t record_images_cycle_index;
  wchar_t record_images_dir[MAX_PATH];
  HANDLE record_thread;
  HANDLE record_stop_event;
  HANDLE record_data_event;
  int record_ring_head;
  int record_ring_tail;
  int record_ring_count;
  uint64_t record_ring_dropped;
  size_t record_cam_bytes[MAX_CAMERAS];
  CRITICAL_SECTION record_lock;
  RecordingRingSlot record_ring[RECORD_RING_CAP];

  // UI selection and execution mode
  int visual_frame_index;
  int inspection_display_start;
  int edit_supervisor_index;
  int selected_supervisor_index;
  AppWorkMode work_mode;
  InspectionExecMode exec_mode;
  int exec_mode_supervisor_index;
  int exec_mode_cycles_left;

  // Mode-specific runtime state
  VerificationRuntimeState verification;
  CalibrationRuntimeState calibration;

  // View and process runtime state
  ChartViewMode chart_view_mode;
  BatchRuntimeState batch;
  BatchCertificateRuntimeState batch_certificate;
  ShiftRuntimeState shift;
  ShiftSimpleReportState shift_report;
  RenderState* render_ctx; // owned by render.c (opaque render runtime state)
  CameraConfig cam_cfgs[MAX_CAMERAS];
  PTP_POOL tp_pool;
  TP_CALLBACK_ENVIRON tp_env;

  // Shared inspection state (protected by status_lock)
  CRITICAL_SECTION status_lock;
  SupervisorRuntimeState sup_rt[MAX_SUPERVISORS];
  int machine_position;
  Image32u display_frame[MAX_CAMERAS];
  Image8u render_frame_view[MAX_CAMERAS]; // one frame view (frame 0) for display conversion
  CameraImageRuntime cam_image[MAX_CAMERAS];
  AppSupervisorCameraBinding supervisor_camera[MAX_SUPERVISORS];
  int supervisor_camera_count;
  int supervisor_to_camera[MAX_SUPERVISORS];
  int supervisor_camera_ready;
  AppGaugeState* gauge_state;
  AppCycleSnapshot cycle_snapshot[2];
  volatile LONG cycle_snapshot_front;
  CRITICAL_SECTION cycle_snapshot_lock;
} AppState;

int app_start(AppState* app);
void app_stop(AppState* app);
void app_clear_images(AppState* app);
int app_run_single_cycle(AppState* app);
void app_set_exec_mode(AppState* app, InspectionExecMode mode);
void app_handle_calibration_prompt(AppState* app);
int app_set_image_recording(AppState* app, int enabled);
int app_is_image_recording(const AppState* app);
int app_resolve_supervisor_camera_index(const AppState* app, int ctx_index);
int app_get_inspection_display_contexts(const AppState* app,
                                        int start_index,
                                        int* out_ctx,
                                        int max_ctx,
                                        int* out_total);
