// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The song's header names colours; the readers need nothing else of Skia, so the check is built without it.
#pragma once
#include <cstdint>
typedef uint32_t SkColor;
#define SK_ColorWHITE 0xffffffffu
#define SK_ColorBLACK 0xff000000u
#define SK_ColorTRANSPARENT 0u
#define SkColorGetA(c) (((c) >> 24) & 0xFF)
#define SkColorGetR(c) (((c) >> 16) & 0xFF)
#define SkColorGetG(c) (((c) >> 8) & 0xFF)
#define SkColorGetB(c) ((c) & 0xFF)
constexpr SkColor SkColorSetARGB(unsigned a, unsigned r, unsigned g, unsigned b) { return a << 24 | r << 16 | g << 8 | b; }
constexpr SkColor SkColorSetRGB(unsigned r, unsigned g, unsigned b) { return SkColorSetARGB(255, r, g, b); }
constexpr SkColor SkColorSetA(SkColor c, unsigned a) { return (c & 0xffffff) | a << 24; }
