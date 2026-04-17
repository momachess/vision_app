#include "standard_measurements.h"

#define STANDARD_MEASUREMENT_ITEMS \
  { L"body_diameter", L"Body Diameter", LIMIT_MODE_BOTH }, \
  { L"rim_diameter", L"Rim Diameter", LIMIT_MODE_BOTH }, \
  { L"rim_diameter_top", L"Rim Diameter Top", LIMIT_MODE_BOTH }, \
  { L"rim_angle_below", L"Rim Angle Below", LIMIT_MODE_BOTH }, \
  { L"rim_angle_above", L"Rim Angle Above", LIMIT_MODE_BOTH }, \
  { L"rim_height_partial", L"Rim Height Partial", LIMIT_MODE_BOTH }, \
  { L"rim_height_total", L"Rim Height Total", LIMIT_MODE_BOTH }, \
  { L"rim_oscillation", L"Rim Oscillation", LIMIT_MODE_BOTH }, \
  { L"rim_ovalization", L"Rim Ovalization", LIMIT_MODE_BOTH }, \
  { L"neck_diameter", L"Neck Diameter", LIMIT_MODE_BOTH }, \
  { L"neck_diameter_min", L"Neck Diameter Min", LIMIT_MODE_BOTH }, \
  { L"neck_diameter_delta", L"Neck Diameter Delta", LIMIT_MODE_BOTH }, \
  { L"neck_height", L"Neck Height", LIMIT_MODE_BOTH }, \
  { L"neck_height_on_thread_crest", L"Neck Height On Thread Crest", LIMIT_MODE_BOTH }, \
  { L"neck_oscillation", L"Neck Oscillation", LIMIT_MODE_BOTH }, \
  { L"shoulder_diameter", L"Shoulder Diameter", LIMIT_MODE_BOTH }, \
  { L"shoulder_height", L"Shoulder Height", LIMIT_MODE_BOTH }, \
  { L"shoulder_height_intersection", L"Shoulder Height Intersection", LIMIT_MODE_BOTH }, \
  { L"shoulder_radius", L"Shoulder Radius", LIMIT_MODE_BOTH }, \
  { L"shoulder_angle", L"Shoulder Angle", LIMIT_MODE_BOTH }, \
  { L"shoulder_swelling", L"Shoulder Swelling", LIMIT_MODE_BOTH }, \
  { L"shoulder_uneven", L"Shoulder Uneven", LIMIT_MODE_BOTH }, \
  { L"thread_oscillation", L"Thread Oscillation", LIMIT_MODE_BOTH }, \
  { L"thread_diameter_crest", L"Thread Diameter Crest", LIMIT_MODE_BOTH }, \
  { L"thread_diameter_root", L"Thread Diameter Root", LIMIT_MODE_BOTH }, \
  { L"thread_pitch", L"Thread Pitch", LIMIT_MODE_BOTH }, \
  { L"thread_lip_height", L"Thread Lip Height", LIMIT_MODE_BOTH }, \
  { L"thread_continuous", L"Thread Continuous", LIMIT_MODE_BOTH }, \
  { L"thread_ovalization", L"Thread Ovalization", LIMIT_MODE_BOTH }, \
  { L"top_flatness", L"Top Flatness", LIMIT_MODE_BOTH }, \
  { L"chuck_oscillation", L"Chuck Oscillation", LIMIT_MODE_BOTH }

static const StandardMeasurementItem k_standard_measurement_items[] = {
  STANDARD_MEASUREMENT_ITEMS
};

#define STANDARD_MEASUREMENT_COUNT \
  ((int)(sizeof(k_standard_measurement_items) / sizeof(k_standard_measurement_items[0])))

const StandardMeasurementList g_standard_measurements = {
  STANDARD_MEASUREMENT_COUNT,
  { STANDARD_MEASUREMENT_ITEMS }
};
