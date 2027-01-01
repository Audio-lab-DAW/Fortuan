// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "core/daily_run.h"

#include <filesystem>
#include <string>

#include "ai/ai.h"
#include "core/app_core.h"
#include "frame/frame.h"

namespace fn {
namespace fs = std::filesystem;

void reportDailyRun(AppCore& app, std::chrono::system_clock::time_point now) {
  auto* services = app.ai();
  const auto& frame = app.frame();
  if (!frame.prefs.flag("general.dailyRunCount") || frame.safeMode() || app.energy().jobsWait() || !services || !services->http)
    return;

  const std::string settings = app.host().settingsDir();
  if (settings.empty()) return;
  const auto hours = std::chrono::duration_cast<std::chrono::hours>(now.time_since_epoch()).count();
  const auto day = hours / 24;
  if (day <= 0) return;

  services->work([http = services->http.get(), settings, day](ai::Jobs::Cancel stop) -> std::function<void()> {
    if (stop || http->stop) return {};
    const auto flags = fs::u8path(settings) / "daily-run";
    std::error_code error;
    fs::create_directories(flags, error);
    // Creating an empty directory claims the day even if two copies start together.
    // Claim before sending so a lost reply can't cause a second count.
    if (error || !fs::create_directory(flags / std::to_string(day), error)) return {};
    if (!stop && !http->stop) {
      ai::HttpRequest request;
      request.method = "POST";
      request.url = "https://login.fortuan421.com/api/daily-run";
      request.body = "1";
      request.headers = {{"Content-Type", "text/plain"}, {"User-Agent", "Fortuan Native"}};
      request.timeoutS = 5;
      request.allowCookies = false;
      http->send(request);
    }
    return {};
  });
}
}
