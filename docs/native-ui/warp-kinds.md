# Warp editing: kinds, settings, pitch line, hits, tempo leader

Ilja's warp page of 30 Dec 2026 (AP4 ST2 PA2 SC2 PT3 HT2 FR3 LD2 OI1 to OI6). The markers themselves: clip-editing.md and warp-tools.

## Where it is

| Part | File |
|---|---|
| What is saved, piece kinds, pitch line | `native/app/song/warp_how.*` |
| Edits (one undo step each) | `native/app/song/warp_edits.cpp` |
| The card with the kinds | `native/app/rest/warp_kinds.*` |
| A marker's menu, tempo leader, kept warps | `native/app/rest/warp_menu.*` |
| Drawing and presses in the warp view | `native/app/arrange/warp_view.cpp` |
| The sound | `native/engine/jobs/aj_stretch.h`, `aj_cx.h`; checked by `native/tests/warp_kinds_check.cpp` |

## What is saved

- `c.warp.mode`: `beats` Drums, `cx` Full Mix, `ton` Solo, `tex` Texture, `pitch` Tape, `auto`, none = Smooth (clips from before).
- `c.warp.pts[i].k`: another kind from this marker on, until the next marker that has one. `=` is the clip's kind again, `smooth` is Smooth.
- `c.warp.gap env gz fl tn ti`: the settings. Only what is not the default is saved.
- `c.warp.ha`, `hc`: hits added and taken away by hand, in seconds of the recording.
- `c.cd.pl`: the pitch line, `[{x, v}]`, beats of the clip's audio and semitones. Two points at one place are a jump.
- `S.tlead`: the clip that leads the song tempo, and the tempo the song had before it.

`warp-markers.json` in the settings folder keeps the warp of each recording (told by its length and loudness). The same file dragged into any song gets its markers back.

## Rules

- A piece without stretching is the recording itself, sample for sample (not for Smooth and Tape).
- `clipfx::warpRender` stretches without the pitch line; only `renderClip` sings it. Tools that look at the sound use the first.
- The kinds in the card are made by a worker from a few seconds of the clip. Nothing is drawn or made while the card is closed.
- Every edit ends in `Song::done`, which sets the tempo again when a clip leads it.
- A new setting: `WarpHow`, `warpHow`, `withHow`, `howJob` (song/warp_how.cpp), the engine's `How`, the card's `build()`. A new kind: `warpKinds()` and `kindName()`.
