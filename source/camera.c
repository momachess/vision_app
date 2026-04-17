#include "camera.h"
#include "common.h"

int camera_open(CameraHandle* cam, const CameraConfig* cfg, CameraBackend backend)
{
  if (!cam || !cfg) return 0;
  cam->backend = backend;
  cam->api = NULL;
  cam->impl = NULL;

  const CameraApi* api = (backend == CAMERA_BACKEND_SAPERA) ? camera_sapera_api() : camera_sim_api();
  if (backend == CAMERA_BACKEND_SAPERA) {
    if (api && api->open && api->open(cam, cfg)) {
      cam->api = api;
      return 1;
    }
    log_error(L"Sapera open failed; falling back to simulator");
    cam->backend = CAMERA_BACKEND_SIM;
  }

  api = camera_sim_api();
  if (!api || !api->open || !api->open(cam, cfg)) {
    return 0;
  }
  cam->api = api;
  cam->backend = CAMERA_BACKEND_SIM;
  return 1;
}

int camera_acquire(CameraHandle* cam, Image8u* out, Image8u* frame0)
{
  if (!cam || !cam->api || !cam->api->acquire) return 0;
  return cam->api->acquire(cam, out, frame0);
}

void camera_release_image(CameraHandle* cam, Image8u* img)
{
  (void)cam;
  if (!img || !img->data) return;
  free(img->data);
  img->data = NULL;
}

void camera_close(CameraHandle* cam)
{
  if (!cam) return;
  if (cam->api && cam->api->close) cam->api->close(cam);
  cam->api = NULL;
  cam->impl = NULL;
}
