// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Connect Claude. Claude on this computer (the desktop app, or Claude Code) works on the open song with the
// assistant's own tools, on the user's own Claude plan: Fortuan sees no key and no login. docs/native-ui/connect-claude.md.
//
//   Claude  --stdio (MCP)-->  this program started with --mcp <folder>  --127.0.0.1 + token-->  the app (Link)
//
// Off until the user connects. The port listens only on this computer, its number and token stand in <folder>/link.json,
// which only the user can read. The thread sleeps in accept(): no timers, nothing while Claude is quiet.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "frame/json.h"

namespace fn::ai {

using frame::Json;

// main() calls this first: `--mcp <folder>` is the program Claude starts. true = it ran, leave with `code`.
bool mcpChild(int argc, const char* const* argv, int& code);

// One message of Claude's answered ("" = a notification, nothing to say). `call` runs a tool in the app:
// (name, input, out text) -> false = failed. For the program above and the tests.
std::string mcpReply(const std::string& line, const std::string& folder,
                     const std::function<bool(const std::string&, const Json&, std::string&)>& call);

// Asks the running app to run a tool; false = no app is listening.
bool linkAsk(const std::string& folder, const std::string& name, const Json& input, std::string& text, bool& ok);

// The app's end.
class Link {
 public:
  // done(text) may be called at once or later, once, on the UI thread
  using Run = std::function<void(const std::string& name, const Json& input, std::function<void(std::string)> done)>;
  using Post = std::function<void(std::function<void()>)>;  // any thread: run this on the UI thread soon
  Link(std::string folder, Run run, Post post);
  ~Link();
  bool open();
  void close();  // also removes link.json
  bool isOpen() const { return fS != nullptr; }

  double patience = 50;  // seconds a call waits before "still working" (Claude gives up at 60); tests shorten it

 private:
  struct State;
  std::string fFolder;
  Run fRun;
  Post fPost;
  std::shared_ptr<State> fS;
};

// ---- setting Claude up
// What Claude is told the tools are: `tools` = [{name, description, inputSchema}].
bool writeToolList(const std::string& folder, const std::string& instructions, const Json& tools);
// The one-file extension for Claude's desktop app (a .mcpb, a zip). Claude asks "Install" when it is opened.
bool writeExtension(const std::string& path, const std::string& folder, const std::string& program, const std::string& version);
std::string claudeCodeProgram();  // where Claude Code is installed, "" = not found
// The arguments that add Fortuan to Claude Code for this user, and that take it away.
std::vector<std::string> claudeCodeAdd(const std::string& claude, const std::string& program, const std::string& folder);
std::vector<std::string> claudeCodeRemove(const std::string& claude);

}  // namespace fn::ai
