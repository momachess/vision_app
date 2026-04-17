#pragma once

#include <windows.h>

typedef void (*ThreadRuntimeTaskFn)(void* task_ctx);

typedef struct ThreadRuntimeWorker {
  void* task_ctx;
  ThreadRuntimeTaskFn task_fn;
  HANDLE start_event;
  HANDLE done_event;
  HANDLE stop_event;
} ThreadRuntimeWorker;

int thread_runtime_start_workers(ThreadRuntimeWorker* workers,
                                 int worker_count,
                                 HANDLE* threads,
                                 HANDLE* done_events,
                                 HANDLE* out_stop_event);
int thread_runtime_run_once(int worker_count,
                            ThreadRuntimeWorker* workers,
                            HANDLE* done_events,
                            HANDLE app_stop_event);
void thread_runtime_stop_workers(int worker_count,
                                 ThreadRuntimeWorker* workers,
                                 HANDLE* threads,
                                 HANDLE stop_event);

