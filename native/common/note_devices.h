// The devices that change or make notes instead of sound: they stand before the instrument and stay on when a track's effects are off.
// The one list for the model (scene.h), the engine and the app.
#pragma once
#include <string_view>

namespace al {

inline bool isNoteDevice(std::string_view t) {
    for (std::string_view k : {"arp", "mutil", "bnotes", "ndelay", "nlen", "nlatch", "nstrum", "nquant", "nvel", "nfilt", "nmono", "nrand", "nrep", "nacc", "nharm", "nseq", "nbend", "nlfo", "ntide", "ncan", "colny", "nhab", "nmet", "nffl", "nans"})
        if (t == k) return true;
    return false;
}

}  // namespace al
