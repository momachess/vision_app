#pragma once

#include "app.h"

typedef struct InspWorkCtx {
  AppState* app;
  int ctx_index;
  int cam_index;
  LARGE_INTEGER freq;
  double insp_ms;
} InspWorkCtx;

typedef struct InspWorkBatch {
  InspWorkCtx ctx[MAX_SUPERVISORS];
  int sup_count;
  volatile LONG next_index;
} InspWorkBatch;

VOID CALLBACK inspect_work_cb(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work);
