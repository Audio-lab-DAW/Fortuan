// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the chat inside Fortuan on the user's own Claude plan. Each question starts the user's own, unchanged
// Claude Code (`claude -p`), which they signed in through Anthropic's own screens; it works on the song through the same
// line as ai/connect.h. Fortuan never sees a login, a token or a key. Rules: docs/native-ui/connect-claude.md.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ai/child.h"

namespace fn::ai {

// what one line of `--output-format stream-json` says
struct PlanLine {
  std::string session;             // to go on with the same conversation
  std::vector<std::string> texts;  // what Claude says
  bool done = false;
  std::string error;               // done, and it went wrong
};
PlanLine planLine(const std::string& line);
bool planSignedIn(const std::string& authStatusJson);
// the options of one question (the question itself goes to stdin)
std::vector<std::string> planArgs(const std::string& claude, const std::string& mcpConfig, const std::string& system,
                                  const std::string& session, const std::string& model);

class PlanChat {
 public:
  using Post = std::function<void(std::function<void()>)>;  // any thread: run this on the UI thread soon
  PlanChat(std::string folder, Post post) : fFolder(std::move(folder)), fPost(std::move(post)) {}

  std::string program;  // Claude Code, "" = not found
  std::string app;      // Fortuan itself, for Claude to reach the song with

  // says(text) as they come, then ended("") or ended(what went wrong), all on the UI thread
  void ask(const std::string& text, const std::string& system, const std::string& model,
           std::function<void(std::string)> says, std::function<void(std::string)> ended);
  // done(true) when the user is signed in; if not, Claude Code opens Anthropic's sign-in in the web browser first
  void signIn(std::function<void(bool)> done);
  void stop();                        // the running question
  void forget() { fSession.clear(); }  // the next one starts a new conversation

 private:
  std::string fFolder, fSession;
  Post fPost;
  std::shared_ptr<int> fRun = std::make_shared<int>(0);  // what an ended or stopped program still sends is dropped
  std::unique_ptr<Child> fChild, fLogin;
};

}  // namespace fn::ai
