#pragma once
#include "common.h"

typedef enum CameraBackend {
  CAMERA_BACKEND_SIM = 0,
  CAMERA_BACKEND_SAPERA = 1
} CameraBackend;

typedef struct CameraApi {
  int (*open)(struct CameraHandle* cam, const CameraConfig* cfg);
  int (*acquire)(struct CameraHandle* cam, Image8u* out, Image8u* frame0);
  void (*close)(struct CameraHandle* cam);
} CameraApi;

typedef struct CameraHandle {
  int backend;
  const CameraApi* api;
  void* impl;
} CameraHandle;

// Unified camera API
int camera_open(CameraHandle* cam, const CameraConfig* cfg, CameraBackend backend);
int camera_acquire(CameraHandle* cam, Image8u* out, Image8u* frame0);
void camera_release_image(CameraHandle* cam, Image8u* img);
void camera_close(CameraHandle* cam);

// Backend APIs
const CameraApi* camera_sim_api(void);
const CameraApi* camera_sapera_api(void);

