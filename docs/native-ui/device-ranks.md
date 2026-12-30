# Main device by rank

Ilja, 29 Dec 2026: a tick so the main sound card connects by itself, a ranked list so the next one takes over when one goes,
and a floating question mark that explains it. Settings > Audio > Sound card, the box at the top; command `audio.byRank`.

- Output and input each have a list. The first ticked device that is connected is used.
- A new list starts with the device in use, so ticking the box changes nothing by itself. New devices go to the end;
  Bluetooth ones and programs in between (BlackHole and such) start unticked.
- It switches when the best one changes: a higher one comes, or the one in use goes. A device picked by hand stays until then.
- Playback goes on over a switch (the unplug question of Safe volume only comes when nothing is left in the list).
- While a take records, a device that is still there is not swapped.

Code: `native/app/core/sound_rank.*`, `core/sound_page.cpp`. Checks: `rankChecks` in `tests/sound_test.cpp`.
Not yet tried with real sound cards.
