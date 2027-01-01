/* Six small units that prove the check works. test.sh builds them, and they never go on a drumlogue.
 *   HEAVY     far too much work                                   has to be refused
 *   RESTLESS  silent, but still working away: what we fear most   has to be refused
 *   SNEAKY    starts a thread that works out of sight             has to be refused
 *   GROWING   asks for more memory the longer it is left on       has to be refused
 *   ECHO      a plain echo that never stops working               has to be refused
 *   RESTED    the same echo with Rest.h                           has to pass */
#include <pthread.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>

#include "../lib/Rest.h"
#include "unit.h"

#if defined(ECHO) || defined(RESTED)
#define KIND k_unit_module_delfx
#else
#define KIND k_unit_module_synth
#endif
extern "C" {
extern const unit_header_t unit_header;
const __unit_header unit_header_t unit_header = {sizeof(unit_header_t), UNIT_TARGET_PLATFORM | KIND, UNIT_API_VERSION, 0, 1, 1, "Example", 0, 1,
                                                 {{0, 100, 0, 50, k_unit_param_type_percent, 0, 0, 0, {"AMOUNT"}}}};
static volatile int32_t amount = 50;
static float phase = 0, level = 0;

#if defined(ECHO) || defined(RESTED)
static float line[2][24000];
static int at = 0;
static Rest rest(0.6f); /* longer than the echo */
__unit_callback void unit_render(const float *in, float *out, uint32_t frames) {
#ifdef RESTED
  const bool sound = rest.listen(in, frames);
  if (rest.resting()) { for (uint32_t i = 0; i < frames * 2; ++i) out[i] = 0.f; return; }
#else
  const bool sound = true;
#endif
  const float back = amount * 0.009f;
  for (uint32_t i = 0; i < frames; ++i) {
    for (int c = 0; c < 2; ++c) {
      float wet = line[c][at];
      for (int k = 0; k < 20; ++k) wet = wet * 0.999f + 1e-9f; /* some work to do */
      out[2 * i + c] = wet;
      line[c][at] = (sound ? in[2 * i + c] : 0.f) + wet * back;
    }
    if (++at == 24000) at = 0;
  }
#ifdef RESTED
  if (rest.heard(out, frames * 2)) for (auto &l : line) for (float &x : l) x = 0.f;
#endif
}
#else
__unit_callback void unit_render(const float *, float *out, uint32_t frames) {
#ifdef GROWING
  static int n = 0;
  static void *volatile kept;
  if (++n % 2000 == 0) { kept = malloc(4000); }
#endif
#ifdef SNEAKY
  static bool begun = false;
  if (!begun) { begun = true; pthread_t t; pthread_create(&t, nullptr, [](void *) -> void * { for (;;) sleep(1); }, nullptr); }
#endif
#ifndef RESTLESS
  if (level < 1e-4f) { level = 0; for (uint32_t i = 0; i < frames * 2; ++i) out[i] = 0.f; return; }
#endif
#ifdef HEAVY
  const int voices = 60;
#else
  const int voices = 4;
#endif
  for (uint32_t i = 0; i < frames; ++i) {
    float s = 0;
    for (int k = 1; k <= voices; ++k) s += std::sin(phase * k);
    phase += 0.02f; if (phase > 6.2831853f) phase -= 6.2831853f;
    level *= 0.9995f; if (level < 1e-6f) level = 0;
    out[2 * i] = out[2 * i + 1] = s * level * 0.1f;
  }
}
#endif
__unit_callback int8_t unit_init(const unit_runtime_desc_t *) { return k_unit_err_none; }
__unit_callback void unit_set_param_value(uint8_t id, int32_t v) { if (id == 0) amount = v; }
__unit_callback void unit_note_on(uint8_t, uint8_t v) { level = v / 127.f; }
__unit_callback void unit_note_off(uint8_t) {}
__unit_callback void unit_gate_on(uint8_t) {}
__unit_callback void unit_gate_off() {}
__unit_callback void unit_all_note_off() {}
}
