#include "camera.h"
#include "config.h"
#include "common.h"

#if USE_SAPERA
#include <corapi.h>
#pragma comment(lib, "D:\\REPOS\\LIBRARIES\\SAPERA_LT_900\\LIB\\corapi.lib")

static int camera_open_impl(CameraHandle* cam, const CameraConfig* cfg)
{
  (void)cam;
  (void)cfg;
  
  CORSTATUS status = CorManOpen();

  return 0;
}

static int camera_acquire_impl(CameraHandle* cam, Image8u* out, Image8u* frame0)
{
  (void)cam;
  (void)out;
  (void)frame0;
  return 0;
}

static void camera_close_impl(CameraHandle* cam)
{
  (void)cam;
  CorManClose();
}

#else

static int camera_open_impl(CameraHandle* cam, const CameraConfig* cfg)
{
  (void)cam; (void)cfg;
  return 0;
}

static int camera_acquire_impl(CameraHandle* cam, Image8u* out, Image8u* frame0)
{
  (void)cam; (void)out; (void)frame0;
  return 0;
}

static void camera_close_impl(CameraHandle* cam)
{
  (void)cam;
}

#endif

const CameraApi* camera_sapera_api(void)
{
  static const CameraApi api = {
    camera_open_impl,
    camera_acquire_impl,
    camera_close_impl
  };
  return &api;
}

