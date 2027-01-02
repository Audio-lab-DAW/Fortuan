// The Grid as an effect (type "grfx", producers' own effects): the same patch and modules as the instrument (grid.cpp),
// with "Sound in" for the track's sound. One held voice at the song's rate, so nothing is added to the delay.
#pragma once
#include <memory>
#include <vector>
#include "../engine/core/json_value.h"

namespace al {
struct RenderContext;
namespace inst {

struct GridEffect {
    virtual ~GridEffect() = default;
    // the device's settings as the song has them: {"g": the patch, "g<module>_<knob>": numbers}. Allocates: off the audio thread.
    // c: the context the devices in the patch are made with (tempo and beat); it outlives the effect
    virtual void load(const JValue& p, double sampleRate, RenderContext* c) = 0;
    // one knob "g<module>_<knob>" to a new number; it glides. Audio thread
    virtual void knob(const std::string& key, double v) = 0;
    // the sound of module i, a Sample, at the song's rate. Off the audio thread, before the first render
    virtual void sound(size_t i, std::shared_ptr<const std::vector<float>> L, std::shared_ptr<const std::vector<float>> R) = 0;
    // n frames of the patch's Output; L and R may not be the buffers written to
    virtual void render(const float* L, const float* R, float* oL, float* oR, int n) = 0;
    virtual int latency() const = 0;   // of the devices in it that look ahead
};
std::unique_ptr<GridEffect> makeGridEffect();

}  // namespace inst
}  // namespace al
