// A warped clip's stretching, the one way for all: the arrangement's renders (ajob.h, kind "stretch"), a clip with devices or a pitch
// (app/clipfx/pitch.cpp), the Pitch tool, Remove silence and the Spectrum window.
//   mode: "" or "smooth" (Smooth), "ton" (Tones), "tex" (Texture), "beats", "pitch" / "repitch" / "re-pitch" (Re-Pitch), "cx" (Complex)
//   q: Complex: "" Normal, "l" Light, "h" High
#pragma once
#include <string>
#include "aj_cx.h"
#include "aj_listen.h"
#include "aj_warp.h"

namespace al {
namespace aj {

inline Chs stretch(const std::vector<const float*>& chs, size_t N, double sr, const std::vector<Pt>& pts, const std::string& mode, const std::string& q) {
    if (chs.empty() || pts.size() < 2) return {};
    if (mode == "pitch" || mode == "repitch" || mode == "re-pitch") return repitch(chs, N, sr, pts);
    if (mode == "beats") { const std::vector<double> on = onsets(chs[0], chs.size() > 1 ? chs[1] : chs[0], N, sr); return beats(chs, N, sr, pts, &on, WarpOpt{}); }
    if (mode == "cx") {
        std::vector<std::pair<double, double>> p; for (const Pt& x : pts) p.emplace_back(x.s, x.t);
        Chs o = cx(chs, N, sr, p, 0, 0, true, q == "l" ? 1 : q == "h" ? 2 : 0); guard(o, peakAbs(chs, N)); return o;
    }
    WarpOpt o; if (mode == "tex") { o.tex = true; o.g = 60; o.f = .25; } else if (mode == "ton") o.ton = true;
    return smooth(chs, N, sr, pts, o);
}

}  // namespace aj
}  // namespace al
