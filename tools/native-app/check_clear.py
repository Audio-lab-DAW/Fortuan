#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
# SPDX-License-Identifier: GPL-3.0-or-later
# Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
"""Clear controls (docs/design/clear-controls.md): what can be found by reading the source.
1. An error that does not say what is wrong ("invalid input", "something went wrong", "missing or invalid").
2. A web button that still changes under the pointer while it is disabled.
   python3 tools/native-app/check_clear.py      exit 1 = something to fix"""
import pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
VAGUE = re.compile(r"something went wrong|unknown error|an error (has )?occurred|missing or invalid|"
                   r"invalid (input|value|data|request|entry|field)s?\b|inputs? (is|are) (missing|invalid)|check your input", re.I)
TEXT = re.compile(r""""(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)*'|`(?:[^`\\]|\\.)*`""")
bad = []


def files(*globs):
    for g in globs:
        for p in sorted(ROOT.glob(g)):
            if not {"node_modules", "tests", "test", "third_party"} & set(p.relative_to(ROOT).parts):
                yield p


for p in files("native/app/**/*.cpp", "native/app/**/*.h", "login/src/*.js", "feedback/src/*.js", "feedback/public/*.js",
               "feedback/public/*.html", "phone/src/*.js", "phone/public/*.js", "phone/public/*.html", "install/*.html"):
    for n, line in enumerate(p.read_text(encoding="utf-8").splitlines(), 1):
        if line.lstrip().startswith(("//", "#include", "*")):
            continue
        shown = line if p.suffix == ".html" else " ".join(TEXT.findall(line))
        if VAGUE.search(shown):
            bad.append(f"{p.relative_to(ROOT)}:{n}: says nothing about what is wrong: {line.strip()[:110]}")

for p in files("feedback/public/*.css", "phone/public/*.css", "install/*.html"):
    css = p.read_text(encoding="utf-8")
    if "button" not in css or ":disabled" not in css:
        continue
    for m in re.finditer(r"([^{}]*):hover(?![^{,]*:not\(:disabled\))[^{]*\{", css):
        if re.search(r"(^|[\s,}])button", m.group(1).split("}")[-1]):
            bad.append(f"{p.relative_to(ROOT)}:{css[:m.end()].count(chr(10)) + 1}: a disabled button reacts to the pointer; write :hover:not(:disabled)")

print("\n".join(bad) if bad else "clear controls: nothing found")
sys.exit(1 if bad else 0)
