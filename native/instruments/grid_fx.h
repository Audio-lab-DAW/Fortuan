// The Grid as an effect (type "grfx", producers' own effects): the same patch and modules as the instrument (grid.cpp),
// with "Sound in" for the track's sound. One held voice at the song's rate, so nothing is added to the delay.
#pragma once
#include <memory>
#include "../engine/core/json_value.h"

namespace al {
namespace inst {

struct GridEffect {
    virtual ~GridEffect() = default;
    // the device's settings as the song has them: {"g": the patch, "g<module>_<knob>": numbers}. Allocates: off the audio thread
    virtual void load(const JValue& p, double sampleRate) = 0;
    // one knob "g<module>_<knob>" to a new number; it glides. Audio thread
    virtual void knob(const std::string& key, double v) = 0;
    // n frames of the patch's Output; L and R may not be the buffers written to
    virtual void render(const float* L, const float* R, float* oL, float* oR, int n) = 0;
};
std::unique_ptr<GridEffect> makeGridEffect();

}  // namespace inst
}  // namespace al
