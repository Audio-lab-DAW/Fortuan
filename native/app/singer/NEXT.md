# Real singers in Vocal: where this stands (28 Dec 2026, paused)

The owner, 28 Dec 2026: the vocals are very important. Work resumes when the owner says usage is added (around New Year), split between Fable and Opus. The sound of 4 steps with model-mf is approved by ear.

Works, checked on Linux:
- `singer_files.*`, `download_window.cpp`: the optional download and its window (`singer_dl_test`: 50 checks). Real cancel in `ai/net*`.
- `sing_main.cpp`, `soulx.*`, `soulx_score.*`, `CMakeLists.txt`: `fortuan-singer`, the program beside the app that runs the network. Sang 5 test lines, in tune within about 10 cents on most notes, vowels on the beat.
- Engine: `engine/core/sung_shelf.h`, `instruments/vox.h` (`Ready`), `thrt.cpp`: finished lines take the lead's place, text key `vn` (`vox_check`: 0 failed).
- `song/tempo.cpp`: the score of a Vocal follows tempo changes (was missing). Built with nothing yet, no test yet.

Written, not in the build yet: `lines.*` (score to lines, cache key). Only its syntax was checked.

Next:
1. Voices: pick six of VocalSet and write `voices/<person>.voice` with `tools/soulx-lab/make_voices.py`. The folder is empty, so `fortuan-singer` has no voice yet.
2. `keeper.*`: a hidden view. For each Vocal of a live scene: lines, cache in `<settings>/sung/<key>.wav`, a set on the shelf, its name as `vn` in the scene (a hook in `Song::sceneFrom` like `setCortexFiles`, live only for `sceneLive`). Queue: newest edit first, then from the playhead on; `stop` for a line nobody wants any more; waits for Energy saver, and for Stop where there is no fast graphics chip; ends the program after a minute without work.
3. The network behind a small interface (sing, stop, done), SoulX first through `ai/child.*`, a fake one for tests.
4. Loudness: one gain a line so that sung parts have an RMS of about 0.5, times the note's loudness (`Line::loud`).
5. Open `openDownload(ai, "soulx")` from a command and from the Vocal window; `vox.alg` offers only what works.
6. `fortuan-singer` into the packages: `build_mac.sh` (join both kinds, sign), the Windows package step, `linux/package.sh`.
7. Tests: rows against `tools/soulx-lab/case-f3.gguf`, lines, queue, cache, tempo. NOTICE.md (ggml, SoulX, VocalSet), docs/native-ui/vocals.md, wording checks, builds on Windows, Mac and web.
