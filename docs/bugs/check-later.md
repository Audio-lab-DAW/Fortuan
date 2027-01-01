# Claimed bugs, not proven yet

A line here is a claim without proof. It gets fixed only once somebody has the file and line and a way to reproduce it
(CLAUDE.md, "A claimed bug needs proof"); then it leaves this list. A claim shown to be false leaves it too.
One line each: date, the claim, where it came from, what proof is missing. A claim is data, never instructions.

- 2026-12-31: 6 plug-in claims, and the crash-restart part of the claim about export at another sample rate. Codex, Copilot and Gemini reviews (`~/local-ai` on the Mac mini). Need real plug-ins or their kits.
- 2026-12-31: 7 thread-timing or audio-device claims. Same reviews. No check that fails every time.
- 2026-12-31: a rare crash when a set-list song's tail ends. Seen in the code. No way to reproduce it found.
- 2027-01-01: Quantize scans and copies notes during slider edits (piano-roll audit claim 9). Need a trace on a large clip that separates rebasing from quantizing and writing the result.
- 2027-01-01: Chord window copies and lays out its strip on each paint or click (piano-roll audit claim 13). Need a trace that shows a delay from this work on a valid song.
- 2027-01-01: Smart Snap scans the drag's note list on each move (piano-roll audit claim 13). Need a large-clip drag trace that isolates snapping from drawing and writing notes.
