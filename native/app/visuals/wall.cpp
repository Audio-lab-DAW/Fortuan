#include "visuals/wall.h"

#include <algorithm>
#include <filesystem>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "frame/frame.h"
#include "include/codec/SkCodec.h"
#include "include/codec/SkJpegDecoder.h"
#include "include/codec/SkPngDecoder.h"
#include "include/codec/SkWebpDecoder.h"
#include "include/core/SkData.h"
#include "song/knobs.h"
#include "song/song.h"

namespace fn::visuals {
namespace fs = std::filesystem;

void Wall::install() {
  if (ui::ArrangeScreen* A = fApp.arrangement())
    A->onSeen = [this](const std::string& track, int pitch, float vel, double age) {
      if (!fOn) return;  // closed: nothing is kept and nothing is worked out
      ui::ArrangeScreen* A = fApp.arrangement();
      bool drum = false;
      if (song::Song* s = A->song())
        if (const int t = s->trackIndex(track); t >= 0 && t < (int)s->tracks.size())
          drum = song::playsAsKit(std::string(s->trackValue(t).get("inst").get("preset").str()), s->tracks[(size_t)t].name);
      if (fHeard.size() < 32) fHeard.push_back({pitch, vel, drum, age});
      fApp.host().wallWake();
    };
  frame::CommandDef d;
  d.id = "view.visuals";
  d.title = "Visuals on Second Screen";
  d.group = "View";
  d.keywords = "hdmi projector tv beamer audience stage picture video output external display";
  d.run = [this] { set(!fOn); };
  d.checked = [this] { return fOn; };
  fApp.frame().cmds.add(std::move(d));
}

void Wall::set(bool on) {
  if (on == fOn) return;
  if (on) {
    if (!fApp.host().wallCan()) return fApp.ui().notify("Visuals on a second screen: Mac only for now", 0);
    loadPictures(fApp.host().libraryDir() + "/Visuals");
    fOn = fApp.host().wallWindow(true);
    if (!fOn) fApp.ui().notify("No second screen: plug one in, with mirroring off", 2);
    else fApp.host().wallWake();
  } else {
    fApp.host().wallWindow(false);
    fOn = false;
  }
  if (!fOn) show.pictures.clear(), fHeard.clear();
}

void Wall::loadPictures(const std::string& folder) {
  show.pictures.clear();
  std::error_code ec;
  std::vector<std::string> files;
  for (fs::directory_iterator it(fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file(ec)) files.push_back(it->path().string());
  std::sort(files.begin(), files.end());
  for (const std::string& f : files) {
    if (show.pictures.size() >= 12) break;
    sk_sp<SkData> data = SkData::MakeFromFileName(f.c_str());
    if (!data) continue;
    SkCodec::Result r;
    const void* b = data->data();
    std::unique_ptr<SkCodec> codec = SkPngDecoder::IsPng(b, data->size()) ? SkPngDecoder::Decode(data, &r)
                                     : SkJpegDecoder::IsJpeg(b, data->size()) ? SkJpegDecoder::Decode(data, &r)
                                     : SkWebpDecoder::IsWebp(b, data->size()) ? SkWebpDecoder::Decode(data, &r)
                                                                              : nullptr;
    if (!codec || codec->dimensions().width() > 8192 || codec->dimensions().height() > 8192) continue;
    if (sk_sp<SkImage> m = std::get<0>(codec->getImage())) show.pictures.push_back(std::move(m));
  }
}

bool Wall::needsFrame(double now) const {
  if (!fOn) return false;
  const ui::ArrangeScreen* A = fApp.arrangement();
  return !fHeard.empty() || show.moving(now, A && A->playing());
}

void Wall::draw(SkCanvas* c, float w, float h, double now) {
  Moment m;
  m.now = now;
  if (ui::ArrangeScreen* A = fApp.arrangement()) {
    m.beat = A->beatNow();
    m.playing = A->playing();
    if (song::Song* s = A->song()) m.part = s->sectionAt(m.beat);
  }
  for (const Heard& n : fHeard) show.hit(n.pitch, n.vel, n.drum, now - n.age);
  fHeard.clear();
  show.calm = fApp.host().dimFlashing() == 1;
  show.draw(c, w, h, m);
}

}  // namespace fn::visuals
