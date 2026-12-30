#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Puts the copyright and licence lines on top of Fortuan's own native source files. Comments only; safe to run again.
Files that are, or contain, other people's work are left alone.  --check lists what still lacks them."""
import re, subprocess, sys

LINES = ("// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev\n"
         "// SPDX-License-Identifier: GPL-3.0-or-later\n"
         "// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).\n")
CORE = "native/engine/core/"
OTHERS = {CORE + n for n in ("biquad.h bufsrc.h convolver.h dyncomp.h graph.h jsmath.h limiter_algos.h nodes_auto.h "
                             "timeline.h waveshaper.h webnodes.h").split()} | {"native/dsp/al_mix.h", "native/app/ai/voice.cpp"}
SKIP_DIRS = ("native/third_party/", "native/app/decks/", "native/app/res/")
FOREIGN = re.compile(r"copyright|\(c\) *\d{4}|SPDX-|chromium|generated|made by tools/|do not edit|public domain|"
                     r"\b(MIT|BSD|LGPL|Apache)\b", re.I)

files = subprocess.check_output(["git", "ls-files", "native"], text=True).splitlines()
todo = []
for f in files:
    if not f.endswith((".cpp", ".h", ".mm", ".inc")) or f in OTHERS or f.startswith(SKIP_DIRS):
        continue
    with open(f, "rb") as fh:
        data = fh.read()
    bom = data.startswith(b"\xef\xbb\xbf")
    body = data[3:] if bom else data
    head = b"\n".join(body.split(b"\n", 40)[:40]).decode("utf-8", "replace")
    if FOREIGN.search(head):
        continue
    todo.append(f)
    if "--check" not in sys.argv:
        add = LINES.replace("\n", "\r\n") if b"\r\n" in body else LINES
        with open(f, "wb") as fh:
            fh.write((b"\xef\xbb\xbf" if bom else b"") + add.encode() + body)
print("\n".join(todo) if "--check" in sys.argv else f"{len(todo)} files")
