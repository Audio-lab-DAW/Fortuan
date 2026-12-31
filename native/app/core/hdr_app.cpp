// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: whether the window draws HDR light (core/ui/hdr.h, docs/native-ui/hdr.md). Asked again when the screen
// under the window, "HDR light", the Energy saver, Lightest look or the frame guard changes.
#include "core/app_core.h"

#include "frame/frame.h"

namespace fn {

void AppCore::hdrLook() {
  if (!fFrame) return;
  auto& p = fFrame->prefs;
  const bool saving = p.flag("performance.lightest") || fEnergy.lightest() || fEnergy.plain();
  const ui::HdrOut next = ui::hdrPlan(fHost.screenLight(), ui::hdrPickOf(p.text("look.hdr")), saving, fHdrGuard.slow());
  if (next == ui::hdr) return;
  ui::hdr = next;
  fUi.invalidateAll();
  fHost.requestFrame();
}

}  // namespace fn
