// Fortuan Native: what Gaia's picture shows (gaia_bodies.cpp): the Earth, the Sun, the Moon and the planets from real maps, Bennu
// from NASA's shape model, and ʻOumuamua as its light says it may be. The maps: native/app/res/bodies/ (tools/native-app/make_bodies.py).
#pragma once
#include <string>
#include <vector>

#include "../../engine/core/earth.h"
#include "include/core/SkImage.h"

namespace fn::dev {
// the body `id` (al::earth::bodyOf) in a square of px pixels, seen from over the longitude clon and latitude clat (degrees). The Earth
// is lit where the sun stands (sp); the others by a sun that goes round them with the hour of the day there (0 .. 24, 12: full)
sk_sp<SkImage> bodyImage(const std::string& id, int px, double clon, double clat, al::earth::Sun sp, double hour);
// the same, kept until it would look different (a pixel of turning)
sk_sp<SkImage> bodyKept(const std::string& id, int px, double clon, double clat, al::earth::Sun sp, double hour);
bool bodyIs(const std::string& id);          // is there such a body?
float bodyRadius(const std::string& id);     // its own radius in that square, 1 = half of it (Saturn leaves room for its rings)
const std::vector<std::string>& bodyIds();
}  // namespace fn::dev
