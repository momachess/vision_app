#include "thread_runtime.h"

static DWORD WINAPI thread_runtime_worker_proc(LPVOID param)
{
  ThreadRuntimeWorker* worker = (ThreadRuntimeWorker*)param;
  if (!worker) return 0;

  HANDLE waits[2] = { worker->stop_event, worker->start_event };
  for (;;) {
    DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    if (wr == WAIT_OBJECT_0) {
      break; // stop requested
    }
    if (wr == WAIT_OBJECT_0 + 1) {
      if (worker->task_fn) worker->task_fn(worker->task_ctx);
      SetEvent(worker->done_event);
      continue;
    }
    break; // wait error
  }

  return 0;
}

static void thread_runtime_cleanup_partial(ThreadRuntimeWorker* workers,
                                           int worker_count,
                                           HANDLE* threads,
                                           HANDLE stop_event)
{
  if (!workers || !threads) return;

  for (int i = 0; i < worker_count; ++i) {
    if (threads[i]) {
      if (stop_event) SetEvent(stop_event);
      break;
    }
  }

  for (int i = 0; i < worker_count; ++i) {
    if (threads[i]) {
      WaitForSingleObject(threads[i], INFINITE);
      CloseHandle(threads[i]);
      threads[i] = NULL;
    }
    if (workers[i].start_event) {
      CloseHandle(workers[i].start_event);
      workers[i].start_event = NULL;
    }
    if (workers[i].done_event) {
      CloseHandle(workers[i].done_event);
      workers[i].done_event = NULL;
    }
  }
}

int thread_runtime_start_workers(ThreadRuntimeWorker* workers,
                                 int worker_count,
                                 HANDLE* threads,
                                 HANDLE* done_events,
                                 HANDLE* out_stop_event)
{
  if (!workers || !threads || !done_events || !out_stop_event || worker_count <= 0) return 0;

  *out_stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (!*out_stop_event) return 0;

  for (int i = 0; i < worker_count; ++i) {
    workers[i].start_event = CreateEventW(NULL, FALSE, FALSE, NULL); // auto-reset
    workers[i].done_event = CreateEventW(NULL, TRUE, FALSE, NULL);    // manual-reset
    workers[i].stop_event = *out_stop_event;
    if (!workers[i].start_event || !workers[i].done_event) {
      thread_runtime_cleanup_partial(workers, worker_count, threads, *out_stop_event);
      CloseHandle(*out_stop_event);
      *out_stop_event = NULL;
      return 0;
    }

    done_events[i] = workers[i].done_event;
    threads[i] = CreateThread(NULL, 0, thread_runtime_worker_proc, &workers[i], 0, NULL);
    if (!threads[i]) {
      thread_runtime_cleanup_partial(workers, worker_count, threads, *out_stop_event);
      CloseHandle(*out_stop_event);
      *out_stop_event = NULL;
      return 0;
    }
  }

  return 1;
}

int thread_runtime_run_once(int worker_count,
                            ThreadRuntimeWorker* workers,
                            HANDLE* done_events,
                            HANDLE app_stop_event)
{
  if (!workers || !done_events || worker_count <= 0) return 0;

  for (int i = 0; i < worker_count; ++i) {
    ResetEvent(workers[i].done_event);
    SetEvent(workers[i].start_event);
  }

  for (;;) {
    DWORD wr = WaitForMultipleObjects((DWORD)worker_count, done_events, TRUE, 50);
    if (wr == WAIT_OBJECT_0) return 1;
    if (app_stop_event && WaitForSingleObject(app_stop_event, 0) == WAIT_OBJECT_0) return 0;
  }
}

void thread_runtime_stop_workers(int worker_count,
                                 ThreadRuntimeWorker* workers,
                                 HANDLE* threads,
                                 HANDLE stop_event)
{
  if (!workers || !threads || worker_count <= 0) {
    if (stop_event) CloseHandle(stop_event);
    return;
  }

  thread_runtime_cleanup_partial(workers, worker_count, threads, stop_event);
  if (stop_event) CloseHandle(stop_event);
}

