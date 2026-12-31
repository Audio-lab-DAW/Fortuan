# Sharing what Fortuan learns

Ilja, 30 December 2026: what the app learns from people playing can be shared with us, so that it learns from everyone. Voluntary,
transparent, "doesn't look scary", "nothing in your face", no personal information. And it is a program for artists that does not
play for them: words on screen say so, without hype.

**What is learned** (`native/app/share/learned.h`): counts only, from every note played by hand (`midiwin::Hub::heard`: computer
keys, MIDI, Push). On each 16th of a bar: how many notes, milliseconds behind the beat, how hard. Note lengths. The step from one
note to the next. Timing only while the song runs; it includes the sound card's delay. No neural network is trained from this yet.

**Settings > General > "Share what Fortuan learns"** (`share.how`): `ask` (default), `always`, `never` (also stops counting).
The first-start setup's last card has a small tick beside Done (Ilja's pick, 31 December): it starts ticked. Done or Look around writes it: ticked `always`, unticked `ask` (`never` stays). Skipped or closed, nothing is written.
A big one is offered under the bell with its size, again after each start; the window lists each item and what it helps improve.
By itself only while what goes is under 64 KB (it is under 1 KB today); anything bigger asks first.

**Asking:** at 500 new notes, at most once a week, never while the song plays: one line under the bell that opens the window. No
card, no sound. **Automatically:** at 200 new notes, at most once a day. The window "What Fortuan learned" (Help menu, or the
row under the setting) shows it in words and every number that goes.

**The server** is the feedback server (`feedback/`, `/api/lessons`). `node tools/lessons.mjs` adds everything up. Giving the sum
back to the app, in a new version, is not built: there is nothing to add up yet.

**A new kind of lesson** (the Push player's learning, for one): a new list in `Learned`, its length in `LISTS` of
`feedback/src/worker.js`, a line in `inWords`, `asSent`, PRIVACY.md and here. Counts only.

Tests: `fortuan_native_feedback_test` (in the app), `npm test` in `feedback/`.
