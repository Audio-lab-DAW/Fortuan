// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Mackie Control and HUI mixing surfaces (Behringer X-Touch, Icon, Mackie and others in those modes), as in the old
// app: 8 motor faders on the levels of 8 tracks, a master fader, knobs on pan, a send, or the selected track's device, equalizer,
// instrument or own controls, Flip (faders and knobs swap), Rec / Solo / Mute / Select and a level meter per track, banks, transport,
// F1 to F8 on the song's sections, automation modes, jog wheel, undo, save, arrows, and the displays. An extender ("Ext", "XT" in its
// name) shows the next 8 tracks. Only what changed is sent; while the song plays it looks 15 times a second.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ctl/hub.h"

namespace fn::ctl {

class Mackie : public Surface {
 public:
  using Send = std::function<void(const uint8_t*, size_t)>;
  Mackie(Hub& hub, const std::string& name, bool hui, Send send);
  const char* profile() const override { return fHui ? "hui" : "mcu"; }
  void attach() override;
  void detach() override;
  bool message(const uint8_t* b, size_t n) override;
  void tick(double now) override;
  double nextDue() const override;
  void refresh() override { soon(); }
  bool saysAgain() const override { return true; }  // a box that is still starting misses the first picture
  void sayAgain() override;
  std::string line(int i) const { return fLcd[i]; }  // Mackie: what its display shows (tests)

 private:
  struct Shown {
    double fader[9], knob[8];  // knob < 0 = none
    std::string name[8], value[8];
    uint32_t rgb[8];
    bool sel[8], mute[8], solo[8], rec[8];
    bool pans = true, solos = false;  // the knobs are pans; a solo is on somewhere
    int section = -1;                 // of F1 to F8, where the song is
    double level[8];                  // dB, while the song plays
  };
  Shown shown();
  void soon();  // paint on the next wake, at most 30 times a second
  void paint();
  void paintMackie(const Shown& s);
  void paintHui(const Shown& s);
  void out(const std::vector<uint8_t>& b) { fSend(b.data(), b.size()); }
  void light(const std::string& key, int v, const std::vector<uint8_t>& b);  // only when v changed
  void led(int note, bool on);
  void zone(int z, int port, bool on);
  void text(const std::string& key, const std::string& s, std::vector<uint8_t> head);
  int track(int strip);                 // index into tracks(), -1 none
  const std::vector<CTrack>& tracks();  // read once for a whole picture
  std::vector<std::string> slots();     // what Pan, Send, Plug-in ... put on the 8 strips, as parameter ids ("" = nothing)
  std::string assigned(int strip) { return fDrawing ? fSlots[(size_t)strip] : slots()[(size_t)strip]; }
  std::string levelId(int strip) { const int t = track(strip); return t < 0 ? "" : "hd:" + tracks()[(size_t)t].id; }
  std::string knobId(int strip) { return fHub.desk.flip && !fHui ? levelId(strip) : assigned(strip); }
  std::string faderId(int strip) { return strip == 8 ? "ms" : fHub.desk.flip && !fHui ? assigned(strip) : levelId(strip); }
  std::vector<std::string> deviceKnobs();  // all of the device that Equalizer, Instrument or Track shows
  void assign(const std::string& knobs);
  void meters(const Shown& s);
  int segments(double db) const;        // 0 to 12
  void section(int i);
  void fader(int i, double v);
  void nudge(const std::string& id, double d);
  void button(const std::string& name, bool on, int i);
  void moveBank(int by);
  void seek(double beat);
  void jog(int steps);
  std::string clock();                  // bar 3, beat 2, sixteenth 2, tick 3 digits

  Hub& fHub;
  Model& fM;
  Send fSend;
  bool fHui, fExt, fColours, fShift = false, fOn = false;
  bool fMarker = false, fMarkerUsed = false, fZoom = false, fScrub = false;
  uint8_t fId;                          // the model number in its SysEx messages; the box tells its own
  std::map<int, std::string> fTouch;    // the faders a hand is on, and what each one moves
  int fMeter[8];
  double fOver[8];                      // until when the red light of a meter stays on
  std::map<std::string, int> fOut;
  std::map<std::string, std::string> fText;
  std::string fLcd[2];
  int fFader[9];                        // the place each motor was sent to
  int fHigh[8] = {};                    // HUI: the first half of a fader move
  int fZone = 0;
  bool fDrawing = false;
  std::vector<CTrack> fTracks;
  std::vector<std::string> fSlots;
  std::map<std::string, double> fAcc;   // smooth value of a knob under its steps
  double fPaintAt = -1, fPainted = -1, fPingAt = -1, fSeekAt = -1, fSeekTo = 0;
};

// what a device is by its name: "mcu", "hui" or "" (neither)
std::string mackieByName(const std::string& device);

}  // namespace fn::ctl
