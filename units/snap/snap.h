#pragma once
/* Snap: a short, sharp sound to play with an analogue drum, for its attack.
 *
 * Click  a tick, for a kick
 * Noise  a burst, for a snare
 * Zap    a fast fall in pitch, for a kick or tom
 * Metal  six clashing tones, for a hat
 *
 * All float, no memory taken, and nothing slow runs for each sample: this chip is shared with the whole drumlogue.
 */
#include <cmath>
#include <cstdint>

class Snap {
 public:
  enum { type, length, tone, pitch, drive, level, count };
  enum { click, noise, zap, metal, types };

  Snap() {
    const int32_t start[count] = {click, 25, 50, 0, 0, 70};
    for (int i = 0; i < count; ++i) value_[i] = start[i];
    quiet();
  }

  void set(uint8_t id, int32_t v) {
    if (id >= count) return;
    static const int32_t low[count] = {0, 0, 0, -24, 0, 0}, high[count] = {types - 1, 100, 100, 24, 100, 100};
    value_[id] = v < low[id] ? low[id] : v > high[id] ? high[id] : v;
    changed_ = true;
  }

  int32_t get(uint8_t id) const { return id < count ? value_[id] : 0; }

  static const char *name(int32_t t) {
    static const char *const names[types] = {"Click", "Noise", "Zap", "Metal"};
    return t >= 0 && t < types ? names[t] : "";
  }

  void hit(uint8_t note, uint8_t velocity) {
    if (velocity == 0) return;
    note_ = note;
    strike_ = velocity / 127.f;
    strike_ *= strike_;
    waiting_ = true;
  }

  void quiet() {
    waiting_ = false;
    changed_ = true;
    env_ = sweep_ = low_ = band_ = last_ = patch_ = 0.f;
    phase_ = 0.f;
    for (int i = 0; i < 6; ++i) part_[i] = 0.f;
  }

  void render(float *out, uint32_t frames) {
    if (waiting_) {
      waiting_ = false;
      patch_ = last_; /* the end of the last hit is faded out, not cut */
      gain_ = strike_;
      env_ = sweep_ = 1.f;
      low_ = band_ = phase_ = 0.f;
      changed_ = true;
    }
    if (env_ <= 0.f && patch_ == 0.f) {
      for (uint32_t i = 0; i < frames * 2; ++i) out[i] = 0.f;
      return;
    }
    if (changed_) {
      changed_ = false;
      work_out();
    }
    for (uint32_t i = 0; i < frames; ++i) {
      const float x = filter(source()) * env_ * gain_;
      const float pushed = x * push_;
      const float y = pushed / (1.f + std::fabs(pushed)) * makeup_ + patch_;
      last_ = y;
      env_ *= fall_;
      sweep_ *= sweep_fall_;
      patch_ *= 0.92f; /* gone in about 2 ms */
      out[2 * i] = out[2 * i + 1] = y;
    }
    if (env_ < 1e-4f) env_ = 0.f; /* stops tiny numbers, which are slow here */
    if (std::fabs(patch_) < 1e-5f) patch_ = 0.f;
    if (env_ == 0.f && patch_ == 0.f) last_ = 0.f;
  }

 private:
  static constexpr float rate = 48000.f;

  void work_out() {
    const float l = value_[length] * 0.01f, t = value_[tone] * 0.01f, d = value_[drive] * 0.01f;
    now_ = value_[type];
    const float up = std::exp2((value_[pitch] + note_ - 60) / 12.f);
    static const float shortest[types] = {0.0008f, 0.002f, 0.004f, 0.006f}, longest[types] = {0.012f, 0.25f, 0.2f, 0.4f};
    const float seconds = shortest[now_] * std::pow(longest[now_] / shortest[now_], l); /* to fall by 20 dB */
    fall_ = std::exp(-2.3026f / (seconds * rate));
    sweep_fall_ = std::exp(-1.f / ((0.002f + 0.02f * l) * rate));
    static const float base[types] = {2200.f, 0.f, 70.f, 1.f};
    step_ = limit(base[now_] * up / rate, 0.f, 0.45f);
    sweep_step_ = now_ == zap ? limit((600.f + 7000.f * t) * up / rate, 0.f, 0.4f) : 0.f;
    static const float clash[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.f, 800.f};
    for (int i = 0; i < 6; ++i) part_step_[i] = limit(clash[i] * 2.f * up / rate, 0.f, 0.45f);
    static const float lowest[types] = {800.f, 500.f, 2000.f, 3500.f}, highest[types] = {14000.f, 12000.f, 16000.f, 13000.f};
    const float cut = lowest[now_] * std::pow(highest[now_] / lowest[now_], t);
    g_ = std::tan(3.14159265f * cut / rate);
    k_ = now_ == metal ? 0.8f : 1.2f;
    a_ = 1.f / (1.f + g_ * (g_ + k_));
    push_ = 1.f + 15.f * d * d;
    const float loud = value_[level] * 0.01f;
    static const float even[types] = {2.0f, 1.9f, 1.8f, 2.4f}; /* so the four are about as loud as each other */
    makeup_ = loud * loud * even[now_] / (1.f + 1.2f * d);
  }

  static float limit(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

  /* A sine from its phase, 0 to 1. Close enough for a drum, and no call to sin. */
  static float sine(float p) {
    const float x = 2.f * p - 1.f;
    const float y = 4.f * x * (1.f - std::fabs(x));
    return -(0.225f * (y * std::fabs(y) - y) + y);
  }

  float white() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return static_cast<int32_t>(seed_) * 4.6566e-10f;
  }

  float source() {
    if (now_ == noise) return white();
    if (now_ == metal) {
      float sum = 0.f;
      for (int i = 0; i < 6; ++i) {
        part_[i] += part_step_[i];
        if (part_[i] >= 1.f) part_[i] -= 1.f;
        sum += part_[i] < 0.5f ? 1.f : -1.f;
      }
      return sum * 0.3f;
    }
    phase_ += step_ + sweep_step_ * sweep_;
    if (phase_ >= 1.f) phase_ -= 1.f;
    const float s = sine(phase_);
    return now_ == click ? s + 0.35f * white() : s;
  }

  /* One two-pole filter. Click and Zap keep what is below TONE, Noise what is around it, Metal what is above it. */
  float filter(float x) {
    const float high = (x - (g_ + k_) * band_ - low_) * a_;
    const float v1 = g_ * high, mid = v1 + band_;
    band_ = mid + v1;
    const float v2 = g_ * mid, bottom = v2 + low_;
    low_ = bottom + v2;
    return now_ == metal ? high : now_ == noise ? mid : bottom;
  }

  volatile int32_t value_[count];
  volatile bool waiting_ = false, changed_ = true;
  volatile float strike_ = 0.f;
  volatile uint8_t note_ = 60;
  int32_t now_ = click;
  uint32_t seed_ = 0x2545F491u;
  float env_, sweep_, low_, band_, last_, patch_, phase_, part_[6], part_step_[6] = {};
  float gain_ = 0.f, fall_ = 0.f, sweep_fall_ = 0.f, step_ = 0.f, sweep_step_ = 0.f;
  float g_ = 0.f, k_ = 1.f, a_ = 1.f, push_ = 1.f, makeup_ = 1.f;
};
