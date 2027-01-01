// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// 421Thalamus (libthalamus), part of thalamus/engine.cpp: included there in order, not compiled alone.
// Fortuan Bridge (common/daw_bridge_dev.h): the card is another DAW. Before each piece is made, on the sound thread, the song is put
// where that DAW stands: it starts and stops with the DAW and jumps where the DAW jumps, to the sample. There is no drift to steer:
// both count the same frames. Play and Stop pressed in Fortuan while the DAW stands work as ever. No lock, no allocation.
static std::atomic<bool> gDawRolls{false};   // the DAW plays: its timeline rules, Fortuan's own loop rests
static bool gDawSpin = false;   // the next start or jump waits for its first pieces: the DAW expects sound from its very first frame
static void dawAt(const al::daw::Block& b) {
    al::daw::setLead((uint32_t)std::max(0, (int)E.graphLead.load(std::memory_order_relaxed)));
    gDawSpin = false;
    const bool was = gDawRolls, rolls = b.playing != 0 && b.beat >= 0; gDawRolls = rolls;
    if (!rolls) { if (was && E.playing.load()) E.stopReq = true; return; }
    BusGraph* g = E.graph; if (!g || E.source.load() != 4) return;
    NPS.takeMap();
    const al::sync::BeatMap* m = NPS.cur.get();
    const double line = g->ctx.lineBpm(), fpb = g->sr * 60.0 / line; if (!(fpb > 0)) return;
    const long long want = std::max(0LL, (long long)std::llround((m ? m->line(b.beat) : b.beat) * fpb));
    if (!was) {   // the DAW starts
        if (!E.playing.load() && !exporting()) { E.outPub = -1; E.stopReq = false; E.waitFrames = 0; E.outFpb.store(fpb); E.seekReq = want; E.playing = true; }
        else E.seekReq = want;
        gDawSpin = true;
        return;
    }
    if (!E.playing.load() || E.recArmed.load() || E.recOn.load() || E.fade != 0 || E.seekReq.load() >= 0) return;   // a take stays where it is
    const long long at = E.playFrame.load(std::memory_order_relaxed) - (E.qFill - E.qRead);
    // another tempo here than there (until the app has set it): the two places move apart by themselves, a jump only when it is heard
    const double songBpm = m ? line * (m->beat((double)(want + 1) / fpb) - m->beat((double)want / fpb)) * fpb : line;
    const bool sameTempo = !(b.bpm > 0) || std::fabs(songBpm - b.bpm) < 0.01;
    if (std::llabs(at - want) > (sameTempo ? 1 : (long long)(0.03 * g->sr))) { E.seekReq = want; gDawSpin = true; }
}
