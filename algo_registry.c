#include "algo_registry.h"
#include "algos.h"

#include <wchar.h>

const AlgoRegistryItem g_algo_registry[] = {
  { L"mean_distance", algo_mean_distance, 0 },
  { L"min_distance",  algo_min_distance, 0 },
  { L"max_distance",  algo_max_distance, 0 },
  { L"shoulder_angle", algo_shoulder_angle, 4 },
};

const int g_algo_registry_count = (int)(sizeof(g_algo_registry) / sizeof(g_algo_registry[0]));

static const AlgoRegistryItem* algo_registry_find_item(const wchar_t* algo_id)
{
  if (!algo_id || algo_id[0] == L'\0') return NULL;
  for (int i = 0; i < g_algo_registry_count; ++i) {
    if (_wcsicmp(g_algo_registry[i].algo_id, algo_id) == 0) {
      return &g_algo_registry[i];
    }
  }
  return NULL;
}

AlgoFn algo_fn_from_id(const wchar_t* algo_id)
{
  const AlgoRegistryItem* item = algo_registry_find_item(algo_id);
  if (item) return item->algo_fn;
  return algo_mean_distance;
}

int algo_required_input_count_from_id(const wchar_t* algo_id)
{
  const AlgoRegistryItem* item = algo_registry_find_item(algo_id);
  if (item) return item->required_input_count;
  return 0;
}
