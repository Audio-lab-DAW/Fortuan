// Fortuan Native: what Gaia keeps in the song and what it does to it: the time and longitude its globe is lit by, and the
// song's tuning when Song tuning or Tone is turned (gaia_song.cpp).
#pragma once
#include <functional>
#include <string>

#include "value.h"

namespace fn::dev {
struct DeviceState;
// this moment in UTC, the day of the year, and the longitude of the computer's time zone (15 degrees an hour)
void setEarthNow(DeviceState& s);
// the song's "tun" moved towards the tone: `pull` 0 = A at 440 Hz, 100 = the tone. null: the usual tuning. false: leave it (no tone picked)
bool earthTuning(const fm::Value& tun, const std::string& tone, double pull, fm::Value& out);
// sets the song's tempo, or puts back the one before if it stands there already (the app; empty in tests)
std::function<void(double)>& songTempo();
// a device, or a list of them, with every Gaia in it whose sun follows the time of saving lit for now (racks too); a whole song the
// same way. The same node when there is nothing to do
fm::Value earthSaved(const fm::Value& v);
fm::Value earthSavedSong(const fm::Value& song);
}  // namespace fn::dev
