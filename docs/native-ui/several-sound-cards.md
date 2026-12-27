# Several sound cards at once

Ilja, 27 Dec 2026: "multiple sound cards, have a framework that you can sync them up, and have multiple speakers with multiple sound
cards", "a little bit more hidden, because it's an advanced feature". Settings > Audio > "Several sound cards…", command `audio.cards`.

- The output of Settings > Audio **leads**: the song is made at its pace. Up to four more play the same sound along.
- Two crystals never run at quite the same speed. `native/dsp/al_follow.h` compares where a card should be with where it is and bends its read
  speed by a few millionths, never by more than 0.2 %. In pretend time it stays within 0.2 ms, at other sample rates, too.
- A card with a longer way of its own (Bluetooth, large buffers) would be late, so the leader waits for the slowest. The window says by how
  many milliseconds; recordings and the playhead count them as the output's latency.
- **Line them up:** a sweep of one second from each card in turn, heard by one microphone. What the cards do not report themselves (their
  own converters, the way through the room) goes into "plays this much later". The first card plays twice, so the microphone's own pace counts, too.
- With one card not one sample is touched. A card that is pulled out keeps its row and comes back by itself.
- Every card plays outputs 1 and 2, or the pair chosen under Output channels where it has that.
- Every output of every card as a speaker of its own (three, four, five speakers, later surround): `speaker-setups.md`.

Code: `native/engine/mix/np_cards.h` (the cards), `core/sound_cards.*` (list and window). Checks: `native/tests/follow_check.cpp`,
`tools/native-lab/np_cards_check.py`, `native/app/tests/room_test.cpp`. Not yet tried with two real cards.
