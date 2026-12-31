// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see plan_chat.h.
#include "ai/plan_chat.h"

#include <filesystem>
#include <fstream>

#include "frame/json.h"

namespace fs = std::filesystem;

namespace fn::ai {

using frame::Json;

PlanLine planLine(const std::string& line) {
  PlanLine r;
  bool ok = false;
  const Json j = Json::parse(line, &ok);
  if (!ok) return r;
  r.session = j.get("session_id");
  const std::string type = j.get("type");
  if (type == "assistant") {
    const Json* m = j.find("message");
    const Json* c = m ? m->find("content") : nullptr;
    if (c)
      for (auto& b : c->a)
        if (b.get("type") == "text" && !b.get("text").empty()) r.texts.push_back(b.get("text"));
  } else if (type == "result") {
    r.done = true;
    const Json* e = j.find("is_error");
    if ((e && e->boolean()) || j.get("subtype") != "success") {
      r.error = j.get("result");
      if (r.error.empty()) r.error = "Claude stopped: " + j.get("subtype") + ".";
    }
  }
  return r;
}

bool planSignedIn(const std::string& s) {
  const Json j = Json::parse(s);
  const Json* in = j.find("loggedIn");
  return in && in->boolean();
}

std::vector<std::string> planArgs(const std::string& claude, const std::string& mcpConfig, const std::string& system,
                                  const std::string& session, const std::string& model) {
  // No built-in tools and no other servers: in this chat Claude can touch the open song and nothing else. The way it signs
  // in is left exactly as the user has it.
  std::vector<std::string> a{claude, "-p", "--output-format", "stream-json", "--verbose", "--tools", "",
                             "--strict-mcp-config", "--mcp-config", mcpConfig, "--allowedTools", "mcp__fortuan",
                             "--disable-slash-commands", "--append-system-prompt", system};
  if (!model.empty()) { a.push_back("--model"); a.push_back(model); }
  if (!session.empty()) { a.push_back("--resume"); a.push_back(session); }
  return a;
}

void PlanChat::stop() {
  ++*fRun;
  fChild.reset();
}

void PlanChat::ask(const std::string& text, const std::string& system, const std::string& model,
                   std::function<void(std::string)> says, std::function<void(std::string)> ended) {
  stop();
  if (program.empty()) { ended("Claude Code is not installed. Press Chat Here in Help > Connect Claude."); return; }
  std::error_code ec;
  fs::create_directories(fs::u8path(fFolder), ec);
  Json servers = Json::object(), one = Json::object(), args = Json::array(), all = Json::object();
  args.push(Json("--mcp"));
  args.push(Json(fFolder));
  one.set("command", app).set("args", args);
  servers.set("fortuan", one);
  all.set("mcpServers", servers);
  const std::string config = fFolder + "/chat-mcp.json", errors = fFolder + "/chat-errors.txt";
  std::ofstream(fs::u8path(config)) << all.dump();
  const int run = *fRun;
  std::weak_ptr<int> life = fRun;
  auto done = std::make_shared<bool>(false);
  fChild = std::make_unique<Child>();
  const bool started = fChild->start(
      planArgs(program, config, system, fSession, model), errors,
      [this, run, life, done, says, ended](const std::string& line) {
        PlanLine l = planLine(line);
        fPost([this, run, life, done, says, ended, l] {
          const auto alive = life.lock();
          if (!alive || *alive != run) return;
          if (!l.session.empty()) fSession = l.session;
          for (const std::string& t : l.texts) says(t);
          if (l.done && !*done) {
            *done = true;
            if (!l.error.empty()) fSession.clear();
            ended(l.error);
          }
        });
      },
      [this, run, life, done, ended, errors](int) {
        fPost([this, run, life, done, ended, errors] {
          const auto alive = life.lock();
          if (!alive || *alive != run || *done) return;
          *done = true;
          std::ifstream f(fs::u8path(errors));
          std::string why;
          std::getline(f, why);
          fSession.clear();
          ended(why.empty() ? "Claude ended without answer." : why.substr(0, 300));
        });
      });
  if (!started) { fChild.reset(); ended("Claude Code could not be started."); return; }
  fChild->say(text);
  fChild->closeInput();
}

void PlanChat::signIn(std::function<void(bool)> done) {
  if (program.empty()) { done(false); return; }
  std::error_code ec;
  fs::create_directories(fs::u8path(fFolder), ec);
  auto out = std::make_shared<std::string>();
  std::weak_ptr<int> life = fRun;
  auto status = [this, out, life, done](std::function<void()> otherwise) {
    out->clear();
    fLogin = std::make_unique<Child>();
    const bool ok = fLogin->start({program, "auth", "status", "--json"}, "", [out](const std::string& l) { *out += l; },
                                  [this, out, life, done, otherwise](int) {
                                    fPost([out, life, done, otherwise] {
                                      if (!life.lock()) return;
                                      if (planSignedIn(*out)) done(true);
                                      else otherwise();
                                    });
                                  });
    if (!ok) { fLogin.reset(); done(false); }
  };
  status([this, status, life, done] {
    // Anthropic's own sign-in, by Claude Code itself
    fLogin = std::make_unique<Child>();
    const bool ok = fLogin->start({program, "auth", "login"}, "", [](const std::string&) {}, [this, status, life, done](int) {
      fPost([status, life, done] {
        if (life.lock()) status([done] { done(false); });
      });
    });
    if (!ok) { fLogin.reset(); done(false); }
  });
}

}  // namespace fn::ai
