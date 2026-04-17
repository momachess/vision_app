#pragma once

typedef struct AppState AppState;

void recording_runtime_reset_state(AppState* app);
int recording_runtime_set_enabled(AppState* app, int enabled);
int recording_runtime_is_enabled(const AppState* app);
void recording_runtime_enqueue_cycle(AppState* app);

