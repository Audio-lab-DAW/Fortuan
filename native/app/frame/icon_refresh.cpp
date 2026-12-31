// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "frame/icon_refresh.h"

#include "fn_version.h"

#include <cstdlib>
#include <filesystem>

#include "frame/store.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#elif defined(__APPLE__)
#include <CoreServices/CoreServices.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fn::frame {
namespace fs = std::filesystem;
namespace {

#if defined(__APPLE__)
void tellSystem(const std::string& app) {
  if (CFURLRef u = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)app.data(), (CFIndex)app.size(), true)) {
    LSRegisterURL(u, true);  // Finder, Launchpad, Spotlight
    CFRelease(u);
  }
  // The Dock keeps the pictures it has drawn in a file of its own and never looks whether an app got another one, not even after
  // a restart. Without that file it draws them all again; macOS opens the Dock again by itself at once.
  char dir[1024] = {};
  std::error_code ec;
  if (const size_t n = confstr(_CS_DARWIN_USER_CACHE_DIR, dir, sizeof dir); n > 0 && n <= sizeof dir)
    fs::remove_all(fs::path(dir) / "com.apple.dock.iconcache", ec);
  char tool[] = "/usr/bin/killall", dock[] = "Dock";
  char* av[] = {tool, dock, nullptr};
  pid_t pid = 0;
  if (posix_spawn(&pid, tool, nullptr, nullptr, av, environ) == 0) waitpid(pid, nullptr, 0);
}
#elif defined(_WIN32)
std::wstring slashes(std::wstring s) {
  for (wchar_t& c : s) if (c == L'/') c = L'\\';
  return s;
}
fs::path known(REFKNOWNFOLDERID id) {
  PWSTR p = nullptr;
  fs::path r;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
  CoTaskMemFree(p);
  return r;
}
void changed(const fs::path& p) { SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSH, p.c_str(), nullptr); }

// The taskbar goes by the time of the pinned shortcut, so a shortcut to this program is written once more.
void writeAgain(const fs::path& link, const std::wstring& exe) {
  IShellLinkW* l = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l)))) return;
  IPersistFile* f = nullptr;
  if (SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&f)))) {
    wchar_t to[MAX_PATH] = {};
    if (SUCCEEDED(f->Load(link.c_str(), STGM_READWRITE)) && SUCCEEDED(l->GetPath(to, MAX_PATH, nullptr, SLGP_RAWPATH))) {
      wchar_t full[MAX_PATH] = {};
      ExpandEnvironmentStringsW(to, full, MAX_PATH);
      if (_wcsicmp(full, exe.c_str()) == 0) {
        l->SetIconLocation(exe.c_str(), 0);
        if (SUCCEEDED(f->Save(link.c_str(), TRUE))) changed(link);
      }
    }
    f->Release();
  }
  l->Release();
}

void tellSystem(const std::string& app) {
  const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
  const fs::path exe = slashes((fs::u8path(app) / "Fortuan Native.exe").wstring());
  changed(exe);
  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, nullptr, nullptr);  // the desktop, the folders, the songs' icon
  Sleep(1500);  // the taskbar asks the same store of pictures, which has to be empty by then
  const fs::path pins = known(FOLDERID_RoamingAppData) / L"Microsoft" / L"Internet Explorer" / L"Quick Launch" / L"User Pinned" / L"TaskBar";
  for (const fs::path& dir : {pins, known(FOLDERID_Desktop), known(FOLDERID_Programs)}) {
    std::error_code ec, e2;
    if (dir.empty()) continue;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
      if (_wcsicmp(it->path().extension().c_str(), L".lnk") == 0 && it->is_regular_file(e2)) writeAgain(it->path(), exe.wstring());
  }
  if (com) CoUninitialize();
}
#else
void tellSystem(const std::string&) {}
#endif

std::string noteFile(const std::string& settingsDir) { return settingsDir + "/icon-shown"; }

}  // namespace

const char* iconId() { return FN_ICON_ID; }

bool iconIsNew(const std::string& settingsDir, bool fresh) {
  std::string was;
  return readFile(noteFile(settingsDir), &was) ? was != iconId() : !fresh;
}

bool refreshIcon(const std::string& app, const std::string& settingsDir, bool fresh) {
  // the updater's checks swap files on machines where somebody works
  if (std::getenv("FN_UPDATE_NO_START") || std::getenv("FN_UPDATE_TEST_OPENED")) return false;
  const bool tell = iconIsNew(settingsDir, fresh);
  // noted first: if that fails, the Dock must not start again at every opening
  std::string was;
  if ((!readFile(noteFile(settingsDir), &was) || was != iconId()) && !writeFileAtomic(noteFile(settingsDir), iconId())) return false;
  if (tell) tellSystem(app);
  return tell;
}

}  // namespace fn::frame
