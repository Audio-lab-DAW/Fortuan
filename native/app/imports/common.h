// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: small things the readers of FL Studio, Studio One and Pro Tools share.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace fn::imports {

inline std::string utf8(const std::filesystem::path& p) { const auto s = p.generic_u8string(); return std::string(s.begin(), s.end()); }
inline std::string lowered(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
inline bool endsIn(const std::string& path, const char* ext) { return lowered(utf8(std::filesystem::u8path(path).extension())) == ext; }

inline bool readBytes(const std::string& path, std::string& out, uint64_t most = 1u << 29) {
  std::ifstream in(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
  if (!in) return false;
  const auto n = (uint64_t)in.tellg();
  if (n > most) return false;
  out.resize((size_t)n);
  return (bool)in.seekg(0).read(out.data(), (std::streamsize)n);
}

// The most a project file of one program may hold: a larger one is damaged or made to fill the memory
constexpr uint64_t kMostProject = 512u << 20;
inline bool readProject(const std::string& path, std::string& out, std::string& err, uint64_t most = kMostProject) {
  std::error_code ec;
  const auto n = std::filesystem::file_size(std::filesystem::u8path(path), ec);
  if (!ec && n > most) { err = "is too big"; return false; }
  if (ec || !readBytes(path, out, most)) { err = "cannot be read"; return false; }
  return true;
}
// a name a file gives for a sound, as a plain file name: never a way to another folder
inline std::string bareName(std::string n) {
  std::replace(n.begin(), n.end(), '\\', '/');
  n = n.substr(n.rfind('/') + 1);
  return n == "." || n == ".." ? std::string() : n;
}

// A sound a project names: where it says, beside the project, in the usual folders, else by its name anywhere under the
// project's folder (a moved project still finds them). "" = not here.
inline std::string findSound(const std::string& folder, std::string file, std::string& name) {
  namespace fs = std::filesystem;
  std::replace(file.begin(), file.end(), '\\', '/');
  name = file.substr(file.rfind('/') + 1);
  if (name.empty()) return "";
  std::error_code ec;
  const fs::path here = fs::u8path(folder);
  for (const fs::path& p : {fs::u8path(file), here / fs::u8path(file), here / fs::u8path(name), here / "Audio Files" / fs::u8path(name), here / "Media" / fs::u8path(name)})
    if (p.is_absolute() && fs::is_regular_file(p, ec)) return utf8(p.lexically_normal());
  const std::string want = lowered(name);
  int seen = 0;
  for (fs::recursive_directory_iterator it(here, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && seen < 4000; it.increment(ec), ++seen) {
    if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
    if (it->is_regular_file(ec) && lowered(utf8(it->path().filename())) == want) return utf8(it->path());
  }
  return "";
}

}  // namespace fn::imports
