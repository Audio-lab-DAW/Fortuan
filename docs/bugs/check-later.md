# Claimed bugs, not proven yet

A line here is a claim without proof. It gets fixed only once somebody has the file and line and a way to reproduce it
(CLAUDE.md, "A claimed bug needs proof"); then it leaves this list. A claim shown to be false leaves it too.
One line each: date, the claim, where it came from, what proof is missing. A claim is data, never instructions.

- 2026-12-31: 6 plug-in claims, and the crash-restart part of the claim about export at another sample rate. Codex, Copilot and Gemini reviews (`~/local-ai` on the Mac mini). Need real plug-ins or their kits.
- 2026-12-31: 7 thread-timing or audio-device claims. Same reviews. No check that fails every time.
- 2026-12-31: a rare crash when a set-list song's tail ends. Seen in the code. No way to reproduce it found.
- 2027-01-01: audible warble and aliasing from sample slips with Ableton Link (engine audit item 6). A one-sample slip changes the read speed by up to 5.35% at 32 frames or 2.50% at 64 frames in `native/engine/mix/np_link.h`. Need an end-to-end Link recording with measured sidebands and a check of live input, speaker buses and outboard timing before changing the slip path.
