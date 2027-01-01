/* Loads a finished unit as the drumlogue would, and puts it through a day of being played and left alone. It only plays:
 * count.c counts the work, and judge.py says whether it is too much. Any kind of unit: synth, delay, reverb or master effect.
 *   load <unit file>                 how hard it works, and whether it rests
 *   load <unit file> <hours>         left on and not played for that long, then played again */
#include <dlfcn.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../lib/Drumlogue.h"
#include "unit.h"

static const int frames = static_cast<int>(drumlogue::blockFrames), rate = static_cast<int>(drumlogue::sampleRate);
static const int second = rate / frames; /* blocks */
static void *lib;
template <class F> F get(const char *n) { void *p = dlsym(lib, n); if (!p) { printf("problem It has no %s\n", n); exit(0); } return reinterpret_cast<F>(p); }
static void start(int id) { syscall(0xD08, 1, id); }
static void stop(int id) { syscall(0xD08, 0, id); }

static const unit_header_t *h;
static void (*render)(const float *, float *, uint32_t);
static void (*set)(uint8_t, int32_t);
static void (*note)(uint8_t, uint8_t) = nullptr, (*note_off)(uint8_t) = nullptr;
static void (*gate)(uint8_t) = nullptr, (*gate_off)() = nullptr, (*all_off)() = nullptr;
static bool synth;
static int ins = 2, next_id = 0, tiny = 0;
static bool broken = false;
static uint32_t seed = 0x2545F491u;
static float white() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return static_cast<int32_t>(seed) * 4.6566e-10f; }

static int label(const char *kind, const std::string &what) { printf("name %d %s %s\n", next_id, kind, what.c_str()); return next_id++; }
enum Feed { nothing, hiss, loud };
static float in[4 * 256], out[4 * 256];
static void feed(Feed f) {
  static const float hush = std::pow(10.f, drumlogue::hissDb / 20.f);
  for (int i = 0; i < frames * ins; ++i) in[i] = f == nothing ? 0.f : white() * (f == hiss ? hush : 0.7f);
}
static void look() {
  for (int i = 0; i < frames * 2; ++i) {
    if (!std::isfinite(out[i])) broken = true;
    if (out[i] != 0.f && std::fabs(out[i]) < 1.17549435e-38f) ++tiny;
  }
}
static void hit(int n, int v) { if (note) note(n, v); if (gate) gate(v); }
static void let_go(int n) { if (note_off) note_off(n); if (gate_off) gate_off(); }
static void usual() { for (unsigned i = 0; i < h->num_params; ++i) set(i, h->params[i].init); }

/* Played hard: a note every 40 ms and a control moving, or loud sound all the time for an effect. Each block is counted. */
static void play(int id, int blocks) {
  for (int b = 0; b < blocks; ++b) {
    feed(loud);
    start(id);
    if (synth && b % 30 == 0) hit(36 + (b / 30 * 7) % 48, 127);
    if (synth && b % 30 == 20) let_go(36 + (b / 30 * 7) % 48);
    render(in, out, frames);
    stop(id);
    look();
  }
  if (synth) for (int n = 0; n < 128; ++n) let_go(n);
}
/* Left alone: a count for each second. */
static void leave(const std::string &after, int seconds, bool never_silent) {
  for (int s = 0; s < seconds; ++s) {
    const int id = label("rest", std::to_string(s) + " " + after);
    for (int b = 0; b < second; ++b) {
      feed(!synth && never_silent ? hiss : nothing); /* made outside the count */
      start(id); render(in, out, frames); stop(id);
      look();
    }
  }
}

int main(int c, char **v) {
  setvbuf(stdout, nullptr, _IOFBF, 1 << 16);
  lib = dlopen(v[1], RTLD_NOW);
  if (!lib) { printf("problem It won't load: %s\n", dlerror()); return 0; }
  h = get<const unit_header_t *>("unit_header");
  const int kind = h->target & UNIT_TARGET_MODULE_MASK;
  synth = kind == k_unit_module_synth;
  ins = kind == k_unit_module_masterfx ? 4 : 2;
  printf("unit %s\nkind %s\n", h->name, synth ? "synth" : kind == k_unit_module_delfx ? "delay" : kind == k_unit_module_revfx ? "reverb" : kind == k_unit_module_masterfx ? "master" : "unknown");
  render = get<unit_render_func>("unit_render");
  set = get<void (*)(uint8_t, int32_t)>("unit_set_param_value");
  if (synth) {
    note = get<void (*)(uint8_t, uint8_t)>("unit_note_on"); note_off = get<void (*)(uint8_t)>("unit_note_off");
    gate = get<void (*)(uint8_t)>("unit_gate_on"); gate_off = get<void (*)()>("unit_gate_off");
    all_off = get<void (*)()>("unit_all_note_off");
  }
  unit_runtime_desc_t d{};
  d.target = h->target; d.api = h->api; d.samplerate = rate; d.frames_per_buffer = frames; d.input_channels = ins; d.output_channels = 2;
  d.get_num_sample_banks = [] { return static_cast<uint8_t>(0); };
  d.get_num_samples_for_bank = [](uint8_t) { return static_cast<uint8_t>(0); };
  d.get_sample = [](uint8_t, uint8_t) { return static_cast<const sample_wrapper_t *>(nullptr); };
  const int ok = get<unit_init_func>("unit_init")(&d);
  if (ok != 0) { printf("problem It refused to start (%d)\n", ok); return 0; }
  if (auto tempo = reinterpret_cast<void (*)(uint32_t)>(dlsym(lib, "unit_set_tempo"))) tempo(120u << 16);
  if (auto go = reinterpret_cast<void (*)()>(dlsym(lib, "unit_resume"))) go();
  usual();

  const int patience = static_cast<int>(drumlogue::restSeconds) + 1;
  if (c > 2) { /* left on */
    const double hours = atof(v[2]);
    printf("hours %s\n", v[2]);
    play(label("before", "playing"), second * 10);
    for (int i = 0; i < 128 && synth; ++i) let_go(i);
    for (int b = 0; b < second * patience; ++b) { feed(synth ? nothing : hiss); render(in, out, frames); }
    const int parts = 10, each = static_cast<int>(hours * 3600 * second / parts / 1000) + 1;
    for (int i = 0; i < parts; ++i) {
      const int id = label("left", std::to_string(i));
      for (int b = 0; b < each; ++b) { feed(synth ? nothing : hiss); start(id); for (int k = 0; k < 1000; ++k) render(in, out, frames); stop(id); look(); }
    }
    play(label("after", "playing"), second * 10);
  } else {
    leave("switched on and never played", 3, false);
    if (!synth) leave("switched on, with only the drums' hiss coming in", 3, true);
    auto both = [&](const std::string &what) { play(label("load", what), second / 2); leave(what, patience, true); };
    both("its usual settings");
    for (unsigned i = 0; i < h->num_params; ++i) set(i, h->params[i].max);
    both("every control at the top");
    for (unsigned i = 0; i < h->num_params; ++i) set(i, h->params[i].min);
    both("every control at the bottom");
    for (unsigned i = 0; i < h->num_params; ++i) {
      if (h->params[i].type == k_unit_param_type_none || h->params[i].min == h->params[i].max) continue;
      const std::string name(h->params[i].name, strnlen(h->params[i].name, UNIT_PARAM_NAME_LEN));
      usual(); set(i, h->params[i].max); both(name + " at the top");
      usual(); set(i, h->params[i].min); both(name + " at the bottom");
    }
    for (int n = 0; n < 200; ++n) {
      const int id = label("load", "random settings " + std::to_string(n + 1));
      for (unsigned i = 0; i < h->num_params; ++i) set(i, h->params[i].min + static_cast<int32_t>(std::fabs(white()) * 0.9999f * (h->params[i].max - h->params[i].min + 1)));
      play(id, second / 5);
    }
    leave("200 random settings", patience, true);
    usual(); leave("put back to its usual settings", 3, true);
    for (int b = 0; b < second * 2; ++b) { feed(synth ? nothing : hiss); for (unsigned i = 0; i < h->num_params; ++i) set(i, b % 2 ? h->params[i].max : h->params[i].min); render(in, out, frames); }
    usual(); leave("its controls moved with nothing playing", patience, true);
    if (synth) {
      hit(60, 127); leave("a note whose end got lost, then all notes off", 0, false);
      for (int b = 0; b < second; ++b) { feed(nothing); render(in, out, frames); }
      all_off(); leave("a note whose end got lost, then all notes off", patience, false);
    }
  }
  if (broken) printf("problem It made a sound that isn't a number\n");
  printf("tiny %d\nplayed\n", tiny);
  return 0;
}
