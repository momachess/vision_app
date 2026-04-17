#include "plc.h"
#include "config.h"
#include "common.h"

// Hilscher cifX implementation notes:
// - Input process data header: word at area 0, offset 0
// - Gauge process data per gauge: LSL, VAL_1..VAL_N, USL words (N = MAX_SUPERVISORS)
// - Output process data: word at area 0, offset 0
// - Bit mapping can be adjusted here to match the PLC project.

#if USE_HILSCHER
#include <CifXUser.h>
#include <CifXErrors.h>
#pragma comment(lib, "D:\\REPOS\\LIBRARIES\\CIFX_50_API\\LIB\\x64\\cifx32dll64.lib")

#define HIL_IO_AREA                      0u
#define HIL_INPUT_OFFSET_BYTES           0u
#define HIL_OUTPUT_OFFSET_BYTES          0u
#define HIL_INPUT_HEADER_SIZE_BYTES      2u
#define HIL_GAUGE_WORD_SIZE_BYTES        2u
#define HIL_GAUGE_VALUE_COUNT_WORDS      (MAX_SUPERVISORS)
#define HIL_GAUGE_VALUES_PER_GAUGE       (2u + HIL_GAUGE_VALUE_COUNT_WORDS) // LSL + N values + USL
#define HIL_GAUGE_BLOCK_OFFSET_BYTES     (HIL_INPUT_OFFSET_BYTES + HIL_INPUT_HEADER_SIZE_BYTES)
#define HIL_GAUGE_BLOCK_SIZE_BYTES       (MAX_GAUGES * HIL_GAUGE_VALUES_PER_GAUGE * HIL_GAUGE_WORD_SIZE_BYTES)
#define HIL_INPUT_SIZE_BYTES             (HIL_INPUT_HEADER_SIZE_BYTES + HIL_GAUGE_BLOCK_SIZE_BYTES)
#define HIL_OUTPUT_SIZE_BYTES            2u
#define HIL_WAIT_READ_TIMEOUT_MS         10u
#define HIL_POLL_SLEEP_MS                2u

#define HIL_BIT_PART_IN_PLACE            (1u << 7)  // input bit from PLC
#define HIL_BIT_POS1_AT_SUP1             (1u << 0)  // input bit: position #1 is in front of supervisor #1
#define HIL_BIT_RESULT_VALID             (1u << 15) // output strobe/valid bit
#define HIL_CTX_PASS_BIT(i)              (1u << (i)) // context pass bits 0..7

typedef struct PlcHilscher {
  CIFXHANDLE h_driver;
  CIFXHANDLE h_channel;
  uint16_t out_word;
  int last_part_in_place;
  uint8_t in_bytes[HIL_INPUT_SIZE_BYTES];
} PlcHilscher;

static int write_output_word(PlcHilscher* h)
{
  if (!h || !h->h_channel) return 0;
  int32_t st = xChannelIOWrite(
    h->h_channel,
    HIL_IO_AREA,
    HIL_OUTPUT_OFFSET_BYTES,
    HIL_OUTPUT_SIZE_BYTES,
    &h->out_word,
    HIL_WAIT_READ_TIMEOUT_MS);
  if (st != CIFX_NO_ERROR) {
    log_errorf(L"Hilscher: xChannelIOWrite failed (0x%08X)", (unsigned)st);
    return 0;
  }
  return 1;
}

static int read_input_header_word(PlcHilscher* h, uint16_t* out_word)
{
  uint8_t header_bytes[HIL_INPUT_HEADER_SIZE_BYTES] = {0};
  int32_t st = 0;
  if (!h || !h->h_channel || !out_word) return 0;
  st = xChannelIORead(
    h->h_channel,
    HIL_IO_AREA,
    HIL_INPUT_OFFSET_BYTES,
    HIL_INPUT_HEADER_SIZE_BYTES,
    header_bytes,
    HIL_WAIT_READ_TIMEOUT_MS);
  if (st != CIFX_NO_ERROR) return 0;
  *out_word = (uint16_t)header_bytes[0] | ((uint16_t)header_bytes[1] << 8);
  return 1;
}

static int read_input_full(PlcHilscher* h)
{
  if (!h || !h->h_channel) return 0;
  memset(h->in_bytes, 0, sizeof(h->in_bytes));
  int32_t st = xChannelIORead(
    h->h_channel,
    HIL_IO_AREA,
    HIL_INPUT_OFFSET_BYTES,
    HIL_INPUT_SIZE_BYTES,
    h->in_bytes,
    HIL_WAIT_READ_TIMEOUT_MS);
  return (st == CIFX_NO_ERROR) ? 1 : 0;
}

static uint16_t decode_le_u16(const uint8_t* src)
{
  if (!src) return 0;
  return ((uint16_t)src[0]) | ((uint16_t)src[1] << 8);
}

static int plc_open_impl(PlcHandle* plc, int sim_cycle_ms)
{
  (void)sim_cycle_ms;
  if (!plc) return 0;

  PlcHilscher* h = (PlcHilscher*)calloc(1, sizeof(PlcHilscher));
  if (!h) return 0;

  int32_t st = xDriverOpen(&h->h_driver);
  if (st != CIFX_NO_ERROR) {
    log_errorf(L"Hilscher: xDriverOpen failed (0x%08X)", (unsigned)st);
    free(h);
    return 0;
  }

  BOARD_INFORMATION bi;
  memset(&bi, 0, sizeof(bi));
  st = xDriverEnumBoards(h->h_driver, 0, sizeof(bi), &bi);
  if (st != CIFX_NO_ERROR) {
    log_errorf(L"Hilscher: xDriverEnumBoards failed (0x%08X)", (unsigned)st);
    xDriverClose(h->h_driver);
    free(h);
    return 0;
  }

  st = xChannelOpen(h->h_driver, (char*)bi.abBoardName, 0, &h->h_channel);
  if (st != CIFX_NO_ERROR) {
    log_errorf(L"Hilscher: xChannelOpen failed (0x%08X)", (unsigned)st);
    xDriverClose(h->h_driver);
    free(h);
    return 0;
  }

  h->out_word = 0u;
  h->last_part_in_place = 0;
  plc_position_reset(plc);
  write_output_word(h); // clear output state at startup
  plc->impl = h;
  log_infof(L"Hilscher: opened board '%S' channel 0", bi.abBoardName);
  return 1;
}

static int plc_wait_part_in_place_impl(PlcHandle* plc, HANDLE stop_event)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h || !h->h_channel) return 0;

  for (;;) {
    if (WaitForSingleObject(stop_event, 0) == WAIT_OBJECT_0) {
      return 0;
    }

    uint16_t in_word = 0u;
    if (read_input_header_word(h, &in_word)) {
      int level = ((in_word & HIL_BIT_PART_IN_PLACE) != 0u) ? 1 : 0;
      if (level && !h->last_part_in_place) {
        int pos1_at_sup1 = ((in_word & HIL_BIT_POS1_AT_SUP1) != 0u) ? 1 : 0;
        plc_position_update_on_part_in_place_edge(plc, pos1_at_sup1);
        h->last_part_in_place = 1;
        return 1; // rising edge
      }
      h->last_part_in_place = level;
    }
    Sleep(HIL_POLL_SLEEP_MS);
  }
}

static int plc_read_input_full_impl(PlcHandle* plc)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h) return 0;
  if (!read_input_full(h)) {
    memset(h->in_bytes, 0, sizeof(h->in_bytes));
    return 0;
  }
  return 1;
}

static int plc_get_position_impl(PlcHandle* plc, int* out_position_1based)
{
  if (!plc || !out_position_1based) return 0;
  *out_position_1based = plc->current_position_1based;
  return (*out_position_1based > 0) ? 1 : 0;
}

static int plc_read_gauges_impl(PlcHandle* plc, PlcGaugeSample* out_samples, int max_samples)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h || !out_samples || max_samples <= 0) return 0;

  int count = max_samples;
  if (count > MAX_GAUGES) count = MAX_GAUGES;
  for (int i = 0; i < count; ++i) {
    size_t gauge_base = (size_t)HIL_GAUGE_BLOCK_OFFSET_BYTES +
                        (size_t)i * HIL_GAUGE_VALUES_PER_GAUGE * HIL_GAUGE_WORD_SIZE_BYTES;
    size_t usl_offset = gauge_base + (size_t)(1u + HIL_GAUGE_VALUE_COUNT_WORDS) * HIL_GAUGE_WORD_SIZE_BYTES;
    out_samples[i].valid = 1;
    out_samples[i].lsl = (double)decode_le_u16(&h->in_bytes[gauge_base + 0]);
    out_samples[i].value_count = MAX_SUPERVISORS;
    for (int s = 0; s < MAX_SUPERVISORS; ++s) {
      size_t value_offset = gauge_base + (size_t)(1 + s) * HIL_GAUGE_WORD_SIZE_BYTES;
      out_samples[i].value_by_supervisor[s] = (double)decode_le_u16(&h->in_bytes[value_offset]);
    }
    out_samples[i].usl = (double)decode_le_u16(&h->in_bytes[usl_offset]);
  }
  return count;
}

static int plc_read_camera_rpm_impl(PlcHandle* plc, double* out_rpm, int max_cameras)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h || !out_rpm || max_cameras <= 0) return 0;
  int count = max_cameras;
  if (count > MAX_CAMERAS) count = MAX_CAMERAS;
  // Read sequencing contract:
  // - Signals/header are read only in plc_wait_part_in_place_impl().
  // - Process image payload is read once per cycle by client via plc_read_input_full().
  // - This function must only decode RPM from the cached input image.
  // PLC mapping (words):
  //   Cam1 -> WORD 2, Cam2..Cam9 -> WORD 7..14.
  static const int k_word_by_cam[MAX_CAMERAS] = {2, 7, 8, 9, 10, 11, 12, 13, 14};
  for (int i = 0; i < count; ++i) {
    int word_idx = k_word_by_cam[i];
    size_t byte_off = (size_t)word_idx * HIL_GAUGE_WORD_SIZE_BYTES;
    if (byte_off + 1 < sizeof(h->in_bytes)) {
      out_rpm[i] = (double)decode_le_u16(&h->in_bytes[byte_off]);
    } else {
      out_rpm[i] = 0.0;
    }
  }
  return count;
}

static void plc_clear_result_impl(PlcHandle* plc)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h) return;
  h->out_word = 0u;
  write_output_word(h);
}

static void plc_send_results_impl(PlcHandle* plc, const int* ctx_pass, int ctx_count)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h || !h->h_channel) return;

  uint16_t out_word = 0u;
  if (ctx_count > MAX_SUPERVISORS) ctx_count = MAX_SUPERVISORS;
  if (ctx_count > 8) ctx_count = 8; // mapped on bits 0..7
  for (int i = 0; i < ctx_count; ++i) {
    if (ctx_pass && ctx_pass[i]) out_word |= (uint16_t)HIL_CTX_PASS_BIT(i);
  }
  out_word |= HIL_BIT_RESULT_VALID;
  h->out_word = out_word;
  write_output_word(h);
}

static void plc_close_impl(PlcHandle* plc)
{
  PlcHilscher* h = plc ? (PlcHilscher*)plc->impl : NULL;
  if (!h) return;

  if (h->h_channel) {
    xChannelClose(h->h_channel);
    h->h_channel = NULL;
  }
  if (h->h_driver) {
    xDriverClose(h->h_driver);
    h->h_driver = NULL;
  }
  free(h);
  plc->impl = NULL;
}

#else

static int plc_open_impl(PlcHandle* plc, int sim_cycle_ms)
{
  (void)plc;
  (void)sim_cycle_ms;
  log_error(L"Hilscher PLC support not enabled in this build.");
  return 0;
}

static int plc_wait_part_in_place_impl(PlcHandle* plc, HANDLE stop_event)
{
  (void)plc;
  (void)stop_event;
  return 0;
}

static int plc_get_position_impl(PlcHandle* plc, int* out_position_1based)
{
  (void)plc;
  (void)out_position_1based;
  return 0;
}

static int plc_read_input_full_impl(PlcHandle* plc)
{
  (void)plc;
  return 0;
}

static int plc_read_gauges_impl(PlcHandle* plc, PlcGaugeSample* out_samples, int max_samples)
{
  (void)plc;
  (void)out_samples;
  (void)max_samples;
  return 0;
}

static int plc_read_camera_rpm_impl(PlcHandle* plc, double* out_rpm, int max_cameras)
{
  (void)plc;
  (void)out_rpm;
  (void)max_cameras;
  return 0;
}

static void plc_clear_result_impl(PlcHandle* plc)
{
  (void)plc;
}

static void plc_send_results_impl(PlcHandle* plc, const int* ctx_pass, int ctx_count)
{
  (void)plc;
  (void)ctx_pass;
  (void)ctx_count;
}

static void plc_close_impl(PlcHandle* plc)
{
  (void)plc;
}

#endif

const PlcApi* plc_hilscher_api(void)
{
  static const PlcApi api = {
    plc_open_impl,
    plc_wait_part_in_place_impl,
    plc_get_position_impl,
    plc_read_input_full_impl,
    plc_read_gauges_impl,
    plc_read_camera_rpm_impl,
    plc_clear_result_impl,
    plc_send_results_impl,
    plc_close_impl
  };
  return &api;
}
