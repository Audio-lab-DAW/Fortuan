// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "soulx.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstring>
#include <map>
#include <random>

#include "ggml-alloc.h"
#include "ggml-backend.h"
#include "ggml-cpu.h"
#include "ggml.h"
#include "gguf.h"

namespace soulx {
namespace {

using T = ggml_tensor*;
using C = ggml_context*;
constexpr int kWidth = 1024, kHeads = 16, kHead = kWidth / kHeads, kLayers = 22, kVocLayers = 30, kFft = 1920, kBins = kFft / 2 + 1;
constexpr float kMelMean = -4.92f, kMelVar = 8.14f;
constexpr double kPi = 3.14159265358979323846;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Mixed radix FFT for the one size needed (1920 = 2^7 * 3 * 5).
void fft(const std::complex<double>* in, std::complex<double>* out, int n, int stride, const std::vector<std::complex<double>>& w, int total) {
  if (n == 1) { out[0] = in[0]; return; }
  const int r = n % 2 == 0 ? 2 : n % 3 == 0 ? 3 : 5, m = n / r;
  for (int k = 0; k < r; k++) fft(in + k * stride, out + k * m, m, stride * r, w, total);
  std::complex<double> t[5];
  const int tw = total / n;
  for (int k = 0; k < m; k++) {
    for (int j = 0; j < r; j++) t[j] = out[j * m + k];
    for (int q = 0; q < r; q++) {
      std::complex<double> s = 0;
      for (int j = 0; j < r; j++) s += t[j] * w[(size_t)((long long)j * (k + q * m) % n * tw)];
      out[q * m + k] = s;
    }
  }
}
const std::vector<std::complex<double>>& twiddles() {
  static const std::vector<std::complex<double>> w = [] {
    std::vector<std::complex<double>> v(kFft);
    for (int i = 0; i < kFft; i++) v[i] = std::polar(1.0, -2 * kPi * i / kFft);
    return v;
  }();
  return w;
}
float hann(int i) { return (float)(0.5 - 0.5 * std::cos(2 * kPi * i / kFft)); }

struct SingerImpl final : Singer {
  ggml_backend_t main = nullptr, cpu = nullptr;
  ggml_backend_sched_t sched = nullptr;
  ggml_backend_buffer_t weightsBuf = nullptr;
  ggml_context* weights = nullptr;
  std::map<std::string, T> w;
  bool fewStep = false, flash = false;
  int threads = 4;
  std::vector<float> basis;  // kMels x kBins
  std::vector<float> voiceMel, mel;
  Score voice;
  Times tm;

  ~SingerImpl() override {
    if (sched) ggml_backend_sched_free(sched);
    if (weightsBuf) ggml_backend_buffer_free(weightsBuf);
    if (weights) ggml_free(weights);
    if (main && main != cpu) ggml_backend_free(main);
    if (cpu) ggml_backend_free(cpu);
  }

  bool load(const std::string& path, bool gpu, int nThreads, std::string& err) {
    const double t0 = now();
    threads = nThreads;
    cpu = ggml_backend_cpu_init();
    ggml_backend_cpu_set_n_threads(cpu, threads);
    if (gpu) main = ggml_backend_init_by_type(GGML_BACKEND_DEVICE_TYPE_GPU, nullptr);
    if (gpu && !main) main = ggml_backend_init_by_type(GGML_BACKEND_DEVICE_TYPE_IGPU, nullptr);
    flash = true;
    if (!main) main = cpu;
    gguf_init_params gp{true, &weights};
    gguf_context* g = gguf_init_from_file(path.c_str(), gp);
    if (!g) { err = "Voice network could not be read."; return false; }
    const int64_t key = gguf_find_key(g, "soulx.meanflow");
    fewStep = key >= 0 && gguf_get_val_bool(g, key);
    weightsBuf = ggml_backend_alloc_ctx_tensors(weights, main);
    FILE* f = fopen(path.c_str(), "rb");
    bool ok = weightsBuf && f;
    std::vector<char> buf;
    for (T t = ok ? ggml_get_first_tensor(weights) : nullptr; t && ok; t = ggml_get_next_tensor(weights, t)) {
      const size_t at = gguf_get_data_offset(g) + gguf_get_tensor_offset(g, gguf_find_tensor(g, t->name));
      buf.resize(ggml_nbytes(t));
#ifdef _WIN32
      ok = _fseeki64(f, (long long)at, SEEK_SET) == 0;
#else
      ok = fseeko(f, (off_t)at, SEEK_SET) == 0;
#endif
      ok = ok && fread(buf.data(), 1, buf.size(), f) == buf.size();
      if (ok) ggml_backend_tensor_set(t, buf.data(), 0, buf.size());
      w[t->name] = t;
      if (!strcmp(t->name, "mel.model.mel_basis") && ok) { basis.resize((size_t)kMels * kBins); memcpy(basis.data(), buf.data(), buf.size()); }
    }
    if (f) fclose(f);
    gguf_free(g);
    if (!ok || basis.empty()) { err = "Voice network file is not complete."; return false; }
    ggml_backend_t both[2] = {main, cpu};
    sched = ggml_backend_sched_new(both, nullptr, main == cpu ? 1 : 2, 8192, false, true);
    tm.load = now() - t0;
    return sched != nullptr;
  }
  std::string device() const override { return ggml_backend_name(main); }

  // --- pieces of the network; a tensor is [width, frames] ---
  T W(const std::string& n) const { return w.at(n); }
  T linear(C c, const std::string& n, T x, bool bias = true) const {
    T y = ggml_mul_mat(c, W(n + ".weight"), x);
    return bias ? ggml_add(c, y, W(n + ".bias")) : y;
  }
  T mlp(C c, const std::string& n, T x) const { return linear(c, n + ".2", ggml_silu(c, linear(c, n + ".0", x))); }
  T padded(C c, T x, T zero3) const { return ggml_concat(c, ggml_concat(c, zero3, x, 1), zero3, 1); }
  static T shifted(C c, T p, int k) { return ggml_view_2d(c, p, p->ne[0], p->ne[1] - 6, p->nb[1], (size_t)k * p->nb[1]); }
  T depthwise(C c, const std::string& n, T x, T zero3) const {  // 7 taps, each a scaled copy of the shifted sound
    T p = padded(c, x, zero3), k = W(n + ".weight"), s = nullptr;
    for (int i = 0; i < 7; i++) {
      T y = ggml_mul(c, shifted(c, p, i), ggml_view_1d(c, k, k->ne[0], (size_t)i * k->nb[1]));
      s = s ? ggml_add(c, s, y) : y;
    }
    return ggml_add(c, s, W(n + ".bias"));
  }
  T layerNorm(C c, const std::string& n, T x) const {
    return ggml_add(c, ggml_mul(c, ggml_norm(c, x, 1e-6f), W(n + ".weight")), W(n + ".bias"));
  }
  T adaNorm(C c, const std::string& n, T x, T step) const { return ggml_mul(c, ggml_rms_norm(c, x, 1e-6f), linear(c, n, step)); }

  T layer(C c, int i, T x, T step, T pos) const {
    const std::string n = "d." + std::to_string(i) + ".";
    const int64_t F = x->ne[1];
    T h = adaNorm(c, n + "n1", x, step);
    auto split = [&](const char* p) { return ggml_reshape_3d(c, ggml_mul_mat(c, W(n + p + ".weight"), h), kHead, kHeads, F); };
    auto turn = [&](T t) { return ggml_rope_ext(c, t, pos, nullptr, kHead, GGML_ROPE_TYPE_NEOX, 0, 10000.f, 1.f, 0.f, 1.f, 0.f, 0.f); };
    T q = ggml_permute(c, turn(split("q_proj")), 0, 2, 1, 3), k = ggml_permute(c, turn(split("k_proj")), 0, 2, 1, 3);
    T v = split("v_proj"), o;
    if (flash) {
      o = ggml_flash_attn_ext(c, q, k, ggml_permute(c, v, 0, 2, 1, 3), nullptr, 1.f / std::sqrt((float)kHead), 0.f, 0.f);
      o = ggml_reshape_2d(c, o, kWidth, F);
    } else {
      T a = ggml_soft_max_ext(c, ggml_mul_mat(c, k, q), nullptr, 1.f / std::sqrt((float)kHead), 0.f);
      o = ggml_mul_mat(c, ggml_cont(c, ggml_permute(c, v, 1, 2, 0, 3)), a);
      o = ggml_cont_2d(c, ggml_permute(c, o, 0, 2, 1, 3), kWidth, F);
    }
    x = ggml_add(c, x, linear(c, n + "o_proj", o, false));
    h = adaNorm(c, n + "n2", x, step);
    h = ggml_mul(c, ggml_silu(c, linear(c, n + "gate", h, false)), linear(c, n + "up", h, false));
    return ggml_add(c, x, linear(c, n + "down", h, false));
  }

  // Builds a graph, gives it its inputs, runs it and reads the result.
  struct In { T t; const void* data; };
  bool run(const std::function<T(C, std::vector<In>&)>& build, std::vector<float>& out, std::string& err) {
    std::vector<uint8_t> mem(ggml_tensor_overhead() * 8192 + ggml_graph_overhead_custom(8192, false));
    C c = ggml_init({mem.size(), mem.data(), true});
    std::vector<In> in;
    T r = build(c, in);
    ggml_cgraph* g = ggml_new_graph_custom(c, 8192, false);
    ggml_set_output(r);
    ggml_build_forward_expand(g, r);
    ggml_backend_sched_reset(sched);
    bool ok = ggml_backend_sched_alloc_graph(sched, g);
    if (ok) {
      for (auto& i : in) if (i.t->buffer) ggml_backend_tensor_set(i.t, i.data, 0, ggml_nbytes(i.t));
      ok = ggml_backend_sched_graph_compute(sched, g) == GGML_STATUS_SUCCESS;
    }
    if (ok) { out.resize(ggml_nelements(r)); ggml_backend_tensor_get(r, out.data(), 0, ggml_nbytes(r)); }
    else err = "Not enough memory to sing this line.";
    ggml_free(c);
    return ok;
  }
  static T input(C c, std::vector<In>& in, ggml_type ty, int64_t a, int64_t b, const void* d) {
    T t = b ? ggml_new_tensor_2d(c, ty, a, b) : ggml_new_tensor_1d(c, ty, a);
    ggml_set_input(t);
    in.push_back({t, d});
    return t;
  }

  static int32_t stepOf(float hz) { return hz > 0 ? std::clamp((int32_t)std::nearbyint(60 * std::log2(std::max(hz, 32.7031956625f) / 32.7031956625f) + 1), 1, 360) : 0; }  // 20 cents a step from C1

  // Notes and phonemes of voice + song -> what the decoder listens to, one row a frame.
  bool condition(const Score& s, std::vector<float>& out, std::string& err) {
    auto join = [](std::vector<int32_t> a, const std::vector<int32_t>& b, int add) { for (int x : b) a.push_back(x + add); return a; };
    const auto ph = join(voice.phoneme, s.phoneme, 0), pi = join(voice.pitch, s.pitch, 0), ty = join(voice.type, s.type, 0),
               fr = join(voice.frame, s.frame, (int)voice.phoneme.size());
    // along a drawn pitch the notes say nothing (as SoulX learned it), and the voice sample needs its own pitch too
    const bool along = !s.f0.empty();
    const std::vector<int32_t> none(pi.size(), 0);
    std::vector<int32_t> f0(1, 0);
    if (along) {
      f0.clear();
      for (const Score* o : {(const Score*)&voice, &s})
        for (size_t i = 0; i < o->frame.size(); ++i) f0.push_back(stepOf(i < o->f0.size() ? o->f0[i] : 0));
    }
    const std::vector<float> zero(512 * 3, 0.f);
    return run([&](C c, std::vector<In>& in) {
      const int64_t n = (int64_t)ph.size();
      T x = ggml_add(c, ggml_add(c, ggml_get_rows(c, W("note_pitch_encoder.weight"), input(c, in, GGML_TYPE_I32, n, 0, along ? none.data() : pi.data())),
                                 ggml_get_rows(c, W("note_type_encoder.weight"), input(c, in, GGML_TYPE_I32, n, 0, ty.data()))),
                     ggml_get_rows(c, W("note_text_encoder.weight"), input(c, in, GGML_TYPE_I32, n, 0, ph.data())));
      T z = input(c, in, GGML_TYPE_F32, 512, 3, zero.data());
      for (int i = 0; i < 4; i++) {
        const std::string p = "preflow." + std::to_string(i) + ".";
        T h = ggml_gelu_erf(c, linear(c, p + "pwconv1", layerNorm(c, p + "norm", depthwise(c, p + "dwconv", x, z))));
        T e = ggml_sqrt(c, ggml_sum_rows(c, ggml_cont(c, ggml_transpose(c, ggml_sqr(c, h)))));  // loudness of each channel over the line
        e = ggml_cont(c, ggml_transpose(c, e));
        e = ggml_div(c, e, ggml_mean(c, e));
        h = ggml_add(c, ggml_add(c, ggml_mul(c, ggml_mul(c, h, e), W(p + "grn.gamma")), W(p + "grn.beta")), h);
        x = ggml_add(c, x, linear(c, p + "pwconv2", h));
      }
      x = ggml_get_rows(c, x, input(c, in, GGML_TYPE_I32, (int64_t)fr.size(), 0, fr.data()));
      x = ggml_add(c, x, ggml_get_rows(c, W("f0_encoder.weight"), input(c, in, GGML_TYPE_I32, (int64_t)f0.size(), 0, f0.data())));
      return mlp(c, "d.cond_mlp", linear(c, "cond_emb", x));
    }, out, err);
  }
  static std::vector<float> wavesOf(float t) {
    std::vector<float> e(kWidth);
    const int h = kWidth / 2;
    for (int i = 0; i < h; i++) { const double f = std::exp(-i * std::log(10000.0) / (h - 1)) * t; e[i] = (float)std::sin(f); e[h + i] = (float)std::cos(f); }
    return e;
  }
  // One look at the sound x (frames x kMels): which way to move it. t = where between noise and song, h = how far.
  bool look(const std::vector<float>& x, const std::vector<float>& cond, float t, float h, std::vector<float>& out, std::string& err) {
    const int64_t F = (int64_t)x.size() / kMels;
    const auto wt = wavesOf(t), wh = wavesOf(h);
    std::vector<int32_t> pos((size_t)F);
    for (int i = 0; i < F; i++) pos[i] = i;
    return run([&](C c, std::vector<In>& in) {
      T step = input(c, in, GGML_TYPE_F32, kWidth, 0, wt.data());
      if (fewStep) step = ggml_add(c, step, linear(c, "d.interval", input(c, in, GGML_TYPE_F32, kWidth, 0, wh.data()), false));
      step = mlp(c, "d.diff_step_mlp", step);
      T y = ggml_add(c, mlp(c, "d.mel_mlp", input(c, in, GGML_TYPE_F32, kMels, F, x.data())), input(c, in, GGML_TYPE_F32, kWidth, F, cond.data()));
      T p = input(c, in, GGML_TYPE_I32, F, 0, pos.data());
      for (int i = 0; i < kLayers; i++) y = layer(c, i, y, step, p);
      return mlp(c, "d.mel_out_mlp", adaNorm(c, "d.norm", y, step));
    }, out, err);
  }
  bool toSound(const std::vector<float>& m, std::vector<float>& wav, std::string& err) {
    const int64_t F = (int64_t)m.size() / kMels;
    const std::vector<float> zero(kWidth * 3, 0.f);
    std::vector<float> s;
    if (!run([&](C c, std::vector<In>& in) {
          T p = padded(c, input(c, in, GGML_TYPE_F32, kMels, F, m.data()), input(c, in, GGML_TYPE_F32, kMels, 3, zero.data())), x = nullptr;
          for (int i = 0; i < 7; i++) { T v = ggml_cont(c, shifted(c, p, i)); x = x ? ggml_concat(c, x, v, 0) : v; }
          x = layerNorm(c, "v.norm", linear(c, "v.embed", x));
          T z = input(c, in, GGML_TYPE_F32, kWidth, 3, zero.data());
          for (int i = 0; i < kVocLayers; i++) {
            const std::string n = "v." + std::to_string(i) + ".";
            T h = ggml_gelu_erf(c, linear(c, n + "pwconv1", layerNorm(c, n + "norm", depthwise(c, n + "dwconv", x, z))));
            x = ggml_add(c, x, ggml_mul(c, linear(c, n + "pwconv2", h), W(n + "gamma")));
          }
          return linear(c, "v.out", layerNorm(c, "v.final_layer_norm", x));
        }, s, err)) return false;
    // loudness and phase of each frame -> sound
    const int pad = (kFft - kHop) / 2;
    std::vector<double> y((size_t)((F - 1) * kHop + kFft), 0.0), e(y.size(), 0.0);
    std::vector<std::complex<double>> a(kFft), b(kFft);
    for (int64_t f = 0; f < F; f++) {
      const float* r = s.data() + f * 2 * kBins;
      for (int k = 0; k < kBins; k++) {
        std::complex<double> v = std::polar(std::min(std::exp((double)r[k]), 100.0), (double)r[kBins + k]);
        if (k == 0 || k == kBins - 1) v = v.real();
        a[k] = std::conj(v);
        if (k && k < kBins - 1) a[kFft - k] = v;
      }
      fft(a.data(), b.data(), kFft, 1, twiddles(), kFft);
      for (int i = 0; i < kFft; i++) { const double h = hann(i); y[f * kHop + i] += b[i].real() / kFft * h; e[f * kHop + i] += h * h; }
    }
    wav.resize((size_t)(F * kHop));
    for (size_t i = 0; i < wav.size(); i++) wav[i] = (float)(y[i + pad] / std::max(e[i + pad], 1e-11));
    return true;
  }
  std::vector<float> melOf(const std::vector<float>& x) const {
    const int pad = (kFft - kHop) / 2, n = (int)x.size(), F = n / kHop;
    std::vector<float> m((size_t)F * kMels);
    std::vector<std::complex<double>> a(kFft), b(kFft);
    for (int f = 0; f < F; f++) {
      for (int i = 0; i < kFft; i++) {
        int j = f * kHop + i - pad;
        if (j < 0) j = -j;
        if (j >= n) j = 2 * (n - 1) - j;
        a[i] = (double)x[(size_t)std::clamp(j, 0, n - 1)] * hann(i);
      }
      fft(a.data(), b.data(), kFft, 1, twiddles(), kFft);
      for (int k = 0; k < kMels; k++) {
        double s = 0;
        for (int i = 0; i < kBins; i++) if (basis[(size_t)k * kBins + i] != 0) s += basis[(size_t)k * kBins + i] * std::sqrt(std::norm(b[i]) + 1e-9);
        m[(size_t)f * kMels + k] = (float)((std::log(std::max(s, 1e-5)) - kMelMean) / std::sqrt(kMelVar));
      }
    }
    return m;
  }

  bool setVoice(const std::vector<float>& wav, const Score& what, std::string& err) override {
    if (wav.size() < kFft) { err = "Voice sample is too short."; return false; }
    voiceMel = melOf(wav);
    voice = what;
    const size_t F = std::min(voiceMel.size() / kMels, voice.frame.size());
    voiceMel.resize(F * kMels);
    voice.frame.resize(F);
    if (!voice.f0.empty()) voice.f0.resize(F);
    return true;
  }
  bool sing(const Score& notes, const Options& o, std::vector<float>& wav, std::string& err, const std::function<bool()>& keepGoing) override {
    if (voiceMel.empty()) { err = "Pick a voice first."; return false; }
    double t0 = now();
    std::vector<float> cond, none, v, u;
    if (!condition(notes, cond, err)) return false;
    const size_t P = voiceMel.size(), N = notes.frame.size() * kMels;
    if (o.guidance > 0) {  // the look without notes and voice
      std::vector<float> zero(notes.frame.size() * kWidth, 0.f);
      if (!run([&](C c, std::vector<In>& in) { return mlp(c, "d.cond_mlp", input(c, in, GGML_TYPE_F32, kWidth, (int64_t)notes.frame.size(), zero.data())); }, none, err)) return false;
    }
    std::vector<float> x = voiceMel;
    x.resize(P + N);
    if (o.noise) memcpy(x.data() + P, o.noise, N * sizeof(float));
    else { std::mt19937 r(o.seed); std::normal_distribution<float> d; for (size_t i = 0; i < N; i++) x[P + i] = d(r); }
    tm.prepare = now() - t0; t0 = now();
    const float h = 1.f / o.steps;
    for (int i = 0; i < o.steps; i++) {
      if (keepGoing && !keepGoing()) { err = "Stopped."; return false; }
      const float t = (fewStep ? i : i + .5f) * h;  // the few-step network is told where a step starts, the first one its middle
      if (!look(x, cond, t, h, v, err)) return false;
      float* d = v.data() + P;
      if (o.guidance > 0) {
        if (!look(std::vector<float>(x.begin() + (long)P, x.end()), none, t, h, u, err)) return false;
        auto spread = [&](const float* a) { double m = 0, s = 0; for (size_t k = 0; k < N; k++) m += a[k]; m /= N; for (size_t k = 0; k < N; k++) s += (a[k] - m) * (a[k] - m); return std::sqrt(s / (N - 1)); };
        const double before = spread(d);
        for (size_t k = 0; k < N; k++) d[k] += o.guidance * (d[k] - u[k]);
        const float g = (float)(.75 * before / spread(d) + .25);
        for (size_t k = 0; k < N; k++) d[k] *= g;
      }
      for (size_t k = 0; k < N; k++) x[P + k] += d[k] * h;
    }
    tm.decode = now() - t0; t0 = now();
    mel.assign(x.begin() + (long)P, x.end());
    const bool ok = toSound(mel, wav, err);
    tm.vocoder = now() - t0;
    return ok;
  }
  const std::vector<float>& lastMel() const override { return mel; }
  Times times() const override { return tm; }
};

}  // namespace

std::unique_ptr<Singer> Singer::open(const std::string& gguf, bool gpu, int threads, std::string& err) {
  auto s = std::make_unique<SingerImpl>();
  if (!s->load(gguf, gpu, threads, err)) return nullptr;
  return s;
}

}  // namespace soulx
