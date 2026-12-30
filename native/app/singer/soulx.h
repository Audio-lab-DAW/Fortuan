// SoulX-Singer (Soul-AILab, Apache 2.0) without PyTorch: notes and phonemes in, 24 kHz singing out. Runs on ggml.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace soulx {

constexpr int kRate = 24000, kHop = 480, kMels = 128;

// One stretch of notes as the network reads it: a phoneme row and, for each 20 ms frame, the row it sings.
struct Score {
  std::vector<int32_t> phoneme, pitch, type;  // same length; pitch is a MIDI note, 0 = rest
  std::vector<int32_t> frame;                 // index into the rows above, one per frame
  std::vector<float> f0;                      // a pitch to follow, Hz, one per frame, 0 = no pitch. Empty: the notes, sung the network's own way
};

struct Options {
  int steps = 4;
  float guidance = 0;    // 0 for the few-step model; the first model needs 3 (and twice the work)
  uint32_t seed = 1;
  const float* noise = nullptr;  // tests only: frames x kMels values in place of the seed
};

struct Times { double load = 0, prepare = 0, decode = 0, vocoder = 0; };

class Singer {
 public:
  virtual ~Singer() = default;
  // gpu: Metal / Vulkan when this build and computer have it, else the processor.
  static std::unique_ptr<Singer> open(const std::string& gguf, bool gpu, int threads, std::string& err);
  virtual std::string device() const = 0;
  // The voice: a short recording (24 kHz mono) and what it sings.
  virtual bool setVoice(const std::vector<float>& wav, const Score& what, std::string& err) = 0;
  // keepGoing is asked before each step; false stops the work.
  virtual bool sing(const Score& notes, const Options& o, std::vector<float>& wav, std::string& err,
                    const std::function<bool()>& keepGoing = {}) = 0;
  virtual const std::vector<float>& lastMel() const = 0;  // tests: frames x kMels
  virtual Times times() const = 0;
};

}  // namespace soulx
