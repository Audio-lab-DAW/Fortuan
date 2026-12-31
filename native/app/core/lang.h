// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The app's words in other languages (Dutch, Spanish, German, French). The code keeps English; a text is looked up
// where it is painted, so names in songs, settings files and tests stay as they were. Only the app's own most seen words
// are in the table (lang_words.inc); everything else stays in English.
#pragma once
#include <string>

namespace fn::lang {

// "en" (or anything not known), "nl", "es", "de", "fr". True when the language changed.
bool set(const std::string& code);
// what to paint for an English text: the word of the language that is set, else the text as it is. Capitals and a "…"
// at the end do not matter: "Save As…" finds "Save as". A text in capitals comes back in capitals.
std::string shown(const std::string& english);

}  // namespace fn::lang
