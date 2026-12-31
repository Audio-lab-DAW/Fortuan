// Fortuan Native: the sound at start-up (Ilja, 31 Dec 2026: every launch, always the same). A small recording built into the
// app (res/sound/start.wav, made by tools/native-app/make_start_sound.py). It plays on the preview voice, so it is in no
// song, no track and no export.
#pragma once
#include <vector>

namespace fn::frame {

// the recording as two channels and its rate; false: not there, or not 16-bit stereo
bool startSound(std::vector<float>& L, std::vector<float>& R, double& rate);

}  // namespace fn::frame
