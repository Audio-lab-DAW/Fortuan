// soulx_bench model.gguf case.gguf [gpu 0/1] [threads] [steps] [guidance] [out.wav]: times one line of song and compares it with PyTorch.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ggml.h"
#include "gguf.h"
#include "soulx.h"

int main(int n, char** a) {
  if (n < 3) return 2;
  ggml_context* c = nullptr;
  gguf_init_params p{false, &c};
  gguf_context* g = gguf_init_from_file(a[2], p);
  if (!g) return 2;
  auto ints = [&](const char* k) { ggml_tensor* t = ggml_get_tensor(c, k); return std::vector<int32_t>((int32_t*)t->data, (int32_t*)t->data + ggml_nelements(t)); };
  auto nums = [&](const char* k) { ggml_tensor* t = ggml_get_tensor(c, k); return t ? std::vector<float>((float*)t->data, (float*)t->data + ggml_nelements(t)) : std::vector<float>(); };
  const soulx::Score voice{ints("v.phoneme"), ints("v.pitch"), ints("v.type"), ints("v.frame")}, song{ints("s.phoneme"), ints("s.pitch"), ints("s.type"), ints("s.frame")};
  const bool gpu = n > 3 && atoi(a[3]);
  const int threads = n > 4 ? atoi(a[4]) : 4;
  soulx::Options o;
  o.steps = n > 5 ? atoi(a[5]) : 4;
  o.guidance = n > 6 ? (float)atof(a[6]) : 0;
  const auto noise = nums("noise"), ref = nums("ref_mel");
  o.noise = noise.data();
  std::string err;
  auto s = soulx::Singer::open(a[1], gpu, threads, err);
  std::vector<float> wav;
  if (!s || !s->setVoice(nums("v.wav"), voice, err)) { printf("failed: %s\n", err.c_str()); return 1; }
  for (int round = 0; round < (gpu ? 2 : 1); round++) {  // the first round on a graphics chip also builds its programs
    if (!s->sing(song, o, wav, err)) { printf("failed: %s\n", err.c_str()); return 1; }
    const auto t = s->times();
    const double len = wav.size() / 24000.0;
    printf("%s, %d threads, %d steps, guidance %.1f: %.1f s of song; load %.2f, prepare %.2f, decoder %.2f, vocoder %.2f s; %.2f s per second of song\n",
           s->device().c_str(), threads, o.steps, o.guidance, len, t.load, t.prepare, t.decode, t.vocoder, (t.prepare + t.decode + t.vocoder) / len);
  }
  if (ref.size() == s->lastMel().size() && !ref.empty()) {
    double d = 0, m = 0;
    for (size_t i = 0; i < ref.size(); i++) { d += std::fabs(ref[i] - s->lastMel()[i]); m += std::fabs(ref[i]); }
    printf("difference to PyTorch (same steps): %.4f, sound size %.4f\n", d / ref.size(), m / ref.size());
  }
  if (n > 7) {
    FILE* f = fopen(a[7], "wb");
    const uint32_t bytes = (uint32_t)wav.size() * 2, rate = 24000;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16); fwrite("data", 1, 4, f); u32(bytes);
    for (float x : wav) u16((uint16_t)(int16_t)std::lround(std::fmax(-1.f, std::fmin(1.f, x)) * 32767));
    fclose(f);
  }
  return 0;
}
