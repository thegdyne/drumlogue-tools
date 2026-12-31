/* Loads a built unit as the drumlogue would and plays it. Runs on ARM, or under qemu-arm. Writes a preview if asked. */
#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "unit.h"
static void *lib;
template <class F> F get(const char *n) { void *p = dlsym(lib, n); if (!p) { printf("missing %s\n", n); exit(1); } return (F)p; }
static int bad = 0;
static void expect(bool ok, const char *what) { if (!ok) { printf("FAIL %s\n", what); bad = 1; } }
int main(int c, char **v) {
  lib = dlopen(v[1], RTLD_NOW);
  if (!lib) { printf("%s\n", dlerror()); return 1; }
  auto *h = get<const unit_header_t *>("unit_header");
  auto init = get<int8_t (*)(const unit_runtime_desc_t *)>("unit_init");
  auto render = get<void (*)(const float *, float *, uint32_t)>("unit_render");
  auto set = get<void (*)(uint8_t, int32_t)>("unit_set_param_value");
  auto on = get<void (*)(uint8_t, uint8_t)>("unit_note_on");
  auto text = get<const char *(*)(uint8_t, int32_t)>("unit_get_param_str_value");
  unit_runtime_desc_t d{}; d.target = h->target; d.api = h->api; d.samplerate = 48000; d.frames_per_buffer = 64; d.input_channels = 2; d.output_channels = 2;
  expect(init(&d) == 0, "init");
  printf("%s, %d controls\n", h->name, h->num_params);
  auto play = [&](int seconds100) { std::vector<float> s; float b[128]; for (int i = 0; i < seconds100 * 480 / 64; ++i) { render(nullptr, b, 64); for (float x : b) s.push_back(x); } return s; };
  auto peak = [&](const std::vector<float> &s) { float p = 0; for (float x : s) { if (!std::isfinite(x)) { expect(false, "not a number"); return 99.f; } p = std::fmax(p, std::fabs(x)); } return p; };
  auto usual = [&] { for (int i = 0; i < h->num_params; ++i) set(i, h->params[i].init); };
  usual();
  expect(peak(play(10)) == 0, "silent before a hit");
  std::vector<float> all;
  for (int t = 0; t <= h->params[0].max; ++t) {
    usual(); set(0, t);
    std::vector<float> r;
    for (int vel : {40, 80, 127}) { on(60, vel); auto s = play(25); float p = peak(s); r.push_back(p); all.insert(all.end(), s.begin(), s.end()); }
    printf("  %-6s peaks %.3f %.3f %.3f\n", text(0, t), r[0], r[1], r[2]);
    expect(r[0] < r[1] && r[1] < r[2], "louder with level"); expect(r[2] > 0.15f, "loud enough");
    play(400); expect(peak(play(5)) == 0, "ends in true silence");
  }
  float top = 0, step = 0; srand(1);
  for (int n = 0; n < 4000; ++n) {
    for (int i = 0; i < h->num_params; ++i) { auto &p = h->params[i]; if (rand() % 3 == 0) set(i, p.min + rand() % (p.max - p.min + 1)); }
    if (rand() % 5 == 0) set(rand() % 24, rand() - RAND_MAX / 2);
    on(rand() % 128, rand() % 128); top = std::fmax(top, peak(play(2)));
  }
  printf("  4000 random hits and settings, highest %.2f\n", top); expect(top < 2.5f, "never far too loud");
  usual(); set(0, 0); set(1, 100); set(4, 0); play(400); on(60, 127); play(1); float before[128]; render(nullptr, before, 64); on(60, 127); float after[128]; render(nullptr, after, 64);
  step = std::fabs(after[0] - before[126]); printf("  jump when struck again %.3f\n", step); expect(step < 0.35f, "no click when struck again");
  if (c > 2) { FILE *f = fopen(v[2], "wb"); fwrite(all.data(), 4, all.size(), f); fclose(f); }
  printf(bad ? "FAILED\n" : "all good\n"); return bad;
}
