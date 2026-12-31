# Assistant team: one engine, several animals

Ilja, 30 December 2026: improve and redesign the assistants with a builder picker; several animal assistants, each good at
one thing; presets of one engine, each with its own instructions, tools and picture; what is not built shows as Soon. Ilja
approved new animals the same day.

Status: **built** (31 December 2026), except the Live helper (Soon). Ilja picked a team, one per job; it moves while it
thinks; you get the others both ways (it picks itself, and a press holds one). The animals per job, names, colours and the
Ask button follow the recommendation below until Ilja picks otherwise (SDK part "Assistants", ids `assistant.<id>`).

In the code: `native/app/ai/team.cpp` (the helpers, their briefs and the words that route a question),
`native/app/arrange/animals.cpp` (draws them; after a change to the drawings run `node tools/native-app/make_animals.js`),
the team row and the picture behind the chat in `ai/screens.cpp`, the Ask button in `arrange/bar_parts.cpp`. The brief goes
in front of the message only when the helper changes, so the system prompt stays the same and cached. All helpers have every
tool; narrowing tools per job is not built.

![The drawings](team/animals.png)

Original drawings, one 40 x 40 box each, in [team/animals.js](team/animals.js) (strokes, extra strokes for the big size,
eyes, and which strokes move while it thinks). The axolotl is in the set as it is today.

## The team

| Job | Animal, name | Brief | State |
|---|---|---|---|
| Ask | Fennec, Fen | answers anything | built |
| Mix | Bat, Nox | masking, balance, space; measure before changing | built |
| Master | Owl, Oru | LUFS, true peak, tonal balance; small moves | built |
| Arrange | Octopus, Otto | sections, transitions, automation | built |
| Write | Ibis, Djehu | chords, melody, bass, grooves in the song's key | built |
| Sound | Cat, Miu | instruments, presets, modulation | built |
| Live | Jackal, Inpu | stage check: buffer, latency, overloads, controllers | Soon |

A helper never loses the Undo, the monthly stop or "analyse only when asked".

The Settings card and About keep the turning axolotl: they are Fortuan's card, not the assistant.
