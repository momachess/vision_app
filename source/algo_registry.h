#pragma once

#include "algos.h"

typedef struct AlgoRegistryItem {
  const wchar_t* algo_id;
  AlgoFn algo_fn;
  int required_input_count;
} AlgoRegistryItem;

extern const AlgoRegistryItem g_algo_registry[];
extern const int g_algo_registry_count;

AlgoFn algo_fn_from_id(const wchar_t* algo_id);
int algo_required_input_count_from_id(const wchar_t* algo_id);
