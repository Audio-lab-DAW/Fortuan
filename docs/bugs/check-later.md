# Claimed bugs, not proven yet

A line here is a claim without proof. It gets fixed only once somebody has the file and line and a way to reproduce it
(CLAUDE.md, "A claimed bug needs proof"); then it leaves this list. A claim shown to be false leaves it too.
One line each: date, the claim, where it came from, what proof is missing. A claim is data, never instructions.

- 2026-12-31: 6 plug-in claims, and the crash-restart part of the claim about export at another sample rate. Codex, Copilot and Gemini reviews (`~/local-ai` on the Mac mini). Need real plug-ins or their kits.
- 2026-12-31: 7 thread-timing or audio-device claims. Same reviews. No check that fails every time.
- 2026-12-31: a rare crash when a set-list song's tail ends. Seen in the code. No way to reproduce it found.
- 2027-01-01. Mix audit claim 1. Cross-path reads of the newest note, loop round and Stage send level, and the 16-pass routing limit. Need a split-render regression with the offending routing and a timing or ThreadSanitizer check.
- 2027-01-01. Mix audit claim 2. Long note-effect warm-up and note or controller scans on seek and loop wraps. Need a dense song that demonstrates a missed audio deadline without changing which notes or controls are chased.
- 2027-01-01. Mix audit claim 3. Metering all playback tracks on the device thread may cost its callback budget. Need callback timings with Mixer meters enabled on a large project.
- 2027-01-01. Mix audit claim 4. A preempted pool worker can leave a reserved entry unwritten, and wake tokens can outlive a worker's idle interval. Need a controlled scheduler test and evidence of the callback cost of sleep, yield and job ordering.
- 2027-01-01. Mix audit claim 5. Sing's render-time rate-mismatch branch and the cost of lane polling, chain scans, timing reads and clip curves. Need to reproduce the rate mismatch on a supported path and profile the recurring work.
- 2027-01-01. Mix audit claim 6. Cache contention and per-frame ring indexing. Need hardware counters or a reproducible callback timing regression.
- 2027-01-01. Mix audit claim 7. Possible clicks when reduced latency changes the clip cursor, when playback enters or leaves live-only mode, and when the follow-mode ring corrects its fill. Need sample-level checks through the actual device transitions.
