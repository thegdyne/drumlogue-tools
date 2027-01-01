#pragma once
/* Rest: stops a unit working when there is nothing to hear. The drumlogue calls a unit 750 times a second for as long as
 * it is switched on, played or not, so a unit that always works keeps the chip warm all day.
 *
 * In a synth:
 *   note on:  rest.wake();
 *   render:   if (rest.resting()) { ...fill out with 0...; return; }
 *             ...work...
 *             if (rest.heard(out, frames * 2)) ...clear filters and so on...
 *
 * In an effect:
 *   render:   const bool sound = rest.listen(in, frames, channels);
 *             if (rest.resting()) { ...fill out with 0, or copy in to out for a master effect...; return; }
 *             ...work, taking 0 in place of the input when sound is false...
 *             if (rest.heard(wet, frames * 2)) ...clear the delay lines...
 *
 * Taking 0 matters. The analogue drums are never truly silent, and their hiss builds up in an echo or a reverb until it
 * is loud enough to keep it awake for good.
 *
 * hold is how long it has to have been quiet. Make it longer than the longest gap in the sound: an echo's longest time.
 * Give heard() the effect's own sound, before the dry one is added.
 */
#include <cstdint>

#include "Drumlogue.h"

class Rest {
 public:
  /* floor: as loud as counts as silence. The default, about -76 dB, is just above the hiss an effect is given. */
  explicit Rest(float hold_seconds = 0.25f, float floor = 1.6e-4f)
      : hold_(static_cast<uint32_t>(hold_seconds * drumlogue::sampleRate)), floor_(floor) {}

  void wake() { quiet_ = 0; resting_ = false; }
  bool resting() const { return resting_; }

  /* What is coming in. Wakes it if there is anything to hear. True while there is, and for 50 ms after. */
  bool listen(const float *in, uint32_t frames, uint32_t channels = 2) {
    if (loud(in, frames * channels)) {
      wake();
      heard_in_ = static_cast<uint32_t>(0.05f * drumlogue::sampleRate);
      return true;
    }
    heard_in_ = heard_in_ > frames ? heard_in_ - frames : 0;
    return heard_in_ > 0;
  }

  /* What it has just made. True once, on the block where it goes to rest. */
  bool heard(const float *made, uint32_t values, uint32_t channels = 2) {
    if (loud(made, values)) {
      quiet_ = 0;
      return false;
    }
    quiet_ += values / channels;
    if (resting_ || quiet_ < hold_) return false;
    return resting_ = true;
  }

 private:
  bool loud(const float *x, uint32_t values) const {
    for (uint32_t i = 0; i < values; ++i)
      if (x[i] > floor_ || x[i] < -floor_) return true;
    return false;
  }
  uint32_t hold_, quiet_ = 0, heard_in_ = 0;
  float floor_;
  volatile bool resting_ = false; /* notes can come from another thread */
};
