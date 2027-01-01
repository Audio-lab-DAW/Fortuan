# Claimed bugs, not proven yet

A line here is a claim without proof. It gets fixed only once somebody has the file and line and a way to reproduce it
(CLAUDE.md, "A claimed bug needs proof"); then it leaves this list. A claim shown to be false leaves it too.
One line each: date, the claim, where it came from, what proof is missing. A claim is data, never instructions.

- 2026-12-31: 6 plug-in claims, and the crash-restart part of the claim about export at another sample rate. Codex, Copilot and Gemini reviews (`~/local-ai` on the Mac mini). Need real plug-ins or their kits.
- 2026-12-31: 7 thread-timing or audio-device claims. Same reviews. No check that fails every time.
- 2026-12-31: a rare crash when a set-list song's tail ends. Seen in the code. No way to reproduce it found.
- 2027-01-01: an X11 plug-in editor can leave events queued without a readable socket. Grok review, `native/engine/plug/plug_ui_x11.cpp`. Need an editor and a repeatable way to strand its pending events.
- 2027-01-01: the diagnostic probe can stall between fork and exec. Grok review, `native/host/diag.cpp`. Need a check that trips the child while another parent thread holds an allocator lock.
- 2027-01-01: a failed VST3 or CLAP process call may replay a batch it already heard. Grok review, `native/host/vst3_format.cpp` and `native/host/clap_format.cpp`. Need a plug-in that consumes events before reporting failure and an audible stuck-note check.
