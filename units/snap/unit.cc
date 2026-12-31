/* What the drumlogue calls. The sound is all in snap.h. */
#include <cstddef>
#include <cstdint>

#include "snap.h"
#include "unit.h"

static Snap snap;

__unit_callback int8_t unit_init(const unit_runtime_desc_t *desc) {
  if (!desc) return k_unit_err_undef;
  if (desc->target != unit_header.target) return k_unit_err_target;
  if (!UNIT_API_IS_COMPAT(desc->api)) return k_unit_err_api_version;
  if (desc->samplerate != 48000) return k_unit_err_samplerate;
  if (desc->output_channels != 2) return k_unit_err_geometry;
  snap.quiet();
  return k_unit_err_none;
}

__unit_callback void unit_teardown() {}
__unit_callback void unit_reset() { snap.quiet(); }
__unit_callback void unit_resume() { snap.quiet(); }
__unit_callback void unit_suspend() {}
__unit_callback void unit_render(const float *, float *out, uint32_t frames) { snap.render(out, frames); }
__unit_callback void unit_set_param_value(uint8_t id, int32_t value) { snap.set(id, value); }
__unit_callback int32_t unit_get_param_value(uint8_t id) { return snap.get(id); }
__unit_callback const char *unit_get_param_str_value(uint8_t id, int32_t value) {
  return id == Snap::type ? Snap::name(value) : "";
}
__unit_callback const uint8_t *unit_get_param_bmp_value(uint8_t, int32_t) { return nullptr; }
__unit_callback void unit_set_tempo(uint32_t) {}
__unit_callback void unit_note_on(uint8_t note, uint8_t velocity) { snap.hit(note, velocity); }
__unit_callback void unit_note_off(uint8_t) {}
__unit_callback void unit_gate_on(uint8_t velocity) { snap.hit(60, velocity); }
__unit_callback void unit_gate_off() {}
__unit_callback void unit_all_note_off() {}
__unit_callback void unit_pitch_bend(uint16_t) {}
__unit_callback void unit_channel_pressure(uint8_t) {}
__unit_callback void unit_aftertouch(uint8_t, uint8_t) {}
__unit_callback void unit_load_preset(uint8_t) {}
__unit_callback uint8_t unit_get_preset_index() { return 0; }
__unit_callback const char *unit_get_preset_name(uint8_t) { return ""; }
