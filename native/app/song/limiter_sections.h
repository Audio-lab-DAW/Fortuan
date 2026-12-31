// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Limiter with settings of its own for each section of the song (28 Dec 2026).
//
// The effect in the song holds them beside its dials: fx.sec = {on, by: {<section id>: {off, p: {gain, sty, alg, ...}}}}. A dial a
// section does not name stands as in the whole song. off: the section goes through unchanged, under the same ceiling. The ceiling
// and everything else (true peak, stages, release) are one for the whole song.
//
//   the engine   gets steps in its automation list (Song::limiterList), so what plays and what is exported are the same; the
//                character is the number `chr` there, and native/model/scene.h says when both ways have to run (`both`)
//   lanes win    a dial with an automation lane that rules follows its lane
//   a section that is moved, renamed or copied keeps its settings: they go by its id
#pragma once
#include <string>
#include <vector>

#include "value.h"

namespace fn::song {

// the dials a section can have for itself, without the character ("alg")
const std::vector<std::string>& limiterSectionKeys();
bool limiterSectionsOn(const fm::Value& fx);                                  // the switch Per section
fm::Value limiterSection(const fm::Value& fx, const std::string& sectionId);  // {off, p}, null = as the whole song
bool limiterWholeOnly(const std::string& alg);  // an algorithm by others: it can't change while the song plays, so it is always the whole song's
fm::Value limiterSectionDials(const fm::Value& fx, const std::string& sectionId);  // all its dials as they are heard there

}  // namespace fn::song
