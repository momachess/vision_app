#pragma once
#include "app.h"
#include "recipe_runtime.h"

// Build configuration
// Set to 1 if Sapera SDK is available in your build environment.
#ifndef USE_SAPERA
#define USE_SAPERA 1
#endif

// Set to 1 to use Hilscher Profinet PLC interface; 0 uses simulator.
#ifndef USE_HILSCHER
#define USE_HILSCHER 1
#endif

// Config file name (loaded at startup)
#define CONFIG_FILE_NAME L"config.yaml"
#define RECIPE_FILE_NAME L"recipes\\default_recipe.yaml"
#define BATCH_FILE_NAME  L"batch_state.yaml"
#define BATCH_CERTIFICATE_FILE_NAME L"batch_certificate_state.yaml"
#define BATCH_CERTIFICATE_HISTORY_NAME L"reports\\batch_certificate.txt"
#define SHIFT_FILE_NAME  L"shift_state.yaml"
#define SHIFT_HISTORY_FILE   L"reports\\shift_history.txt"
#define SHIFT_REPORT_FILE_NAME L"shift_report_state.yaml"
#define SHIFT_REPORT_HISTORY_FILE  L"reports\\shift_report_history.txt"
