// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a place that keeps songs (Ilja, 27 Dec 2026: "save your projects on that cloud or your own server", also
// "without an account"). A Place is a small store of files by name: a folder that iCloud Drive, Dropbox or Syncthing
// carries along, or a WebDAV server (Nextcloud, a NAS at home, Fortuan's own small server in tools/own-server).
// What lies in it: docs/native-ui/cloud.md. Every call blocks: worker threads only (keeper.h).
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ai/net.h"

namespace fn::cloud {

struct Answer {
  enum Kind { Ok, Missing, Offline, Refused, Full, Failed } kind = Ok;
  std::string err;  // in words a user reads
  explicit operator bool() const { return kind == Ok; }
};
struct Item { std::string name, tag; };  // tag: another one when the file changed

class Place {
 public:
  virtual ~Place() = default;
  // names are "a/b", made of letters, digits, '.', '-' and '_' only
  virtual Answer list(const std::string& dir, std::vector<Item>& out) = 0;  // the files in it; a folder that is not there is empty
  virtual Answer get(const std::string& name, std::string& data) = 0;
  virtual Answer put(const std::string& name, const std::string& data) = 0;  // makes the folders it needs
  virtual Answer remove(const std::string& name) = 0;                        // a file or a folder; gone already = Ok
  virtual void stop() {}                                                     // the app closes: what runs ends soon
};

// `folder` is the one the user picked; the songs go into "Fortuan Cloud" in it (or into itself when it is that folder)
std::string cloudFolder(const std::string& folder);
std::unique_ptr<Place> folderPlace(const std::string& folder);
std::unique_ptr<Place> plainPlace(const std::string& folder);  // exactly this folder; it is made when the one it lies in is there

struct Login { std::string url, user, key; };  // url: the WebDAV folder "Fortuan Cloud" is made in
std::unique_ptr<Place> davPlace(std::unique_ptr<ai::Http> http, const Login& l);

// ---- addresses
// What a user types as a full address: "https://" in front unless it is a computer at home (localhost, 192.168..., nas.local),
// no slash at the end. port: added where none is given at home. "" and err when it is none, or when it would send a password unprotected.
std::string cleanAddress(const std::string& typed, std::string& err, int port = 0);
bool atHome(const std::string& host);

// ---- signing in, on a worker
// Nextcloud in the web browser: openUrl gets the page to show, then this waits until the user said yes there (10 minutes at most)
Answer nextcloudLogin(ai::Http& http, const std::string& address, const std::function<void(const std::string& url)>& openUrl,
                      const std::atomic<bool>& cancel, Login& out, double pollS = 2);
// Fortuan's own server: a code of eight signs gives this computer a key of its own
Answer ownServerJoin(ai::Http& http, const std::string& address, const std::string& code, const std::string& computer, Login& out);
Answer ownServerCode(ai::Http& http, const Login& l, std::string& code);  // a new code for the next computer

// ---- the parts, for the tests
std::string base64(const std::string& s);
std::string urlPart(const std::string& s);                               // one piece of an address, percent-encoded
bool readListing(const std::string& xml, std::vector<Item>& out);        // a WebDAV answer (207): the files, not the folders

}  // namespace fn::cloud
