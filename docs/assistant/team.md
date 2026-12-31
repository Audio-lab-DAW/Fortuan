# Assistant team: one engine, several animals

Ilja, 30 December 2026: improve and redesign the assistants with a builder picker; several animal assistants, each good at
one thing; presets of one engine, each with its own instructions, tools and picture; what is not built shows as Soon. Ilja
approved new animals the same day.

Status: **planned**. The picks are open in the Desktop and Mobile SDK, part "Assistants". The app still shows the axolotl.

![The drawings](team/animals.png)

Original drawings, one 40 x 40 box each, in [team/animals.js](team/animals.js) (strokes, extra strokes for the big size,
eyes, and which strokes move while it thinks). The axolotl is in the set as it is today.

## Recommended team (not yet picked)

A preset is data only: id, name, animal, colour, instructions added to the system prompt (`Skills::systemPrompt`,
native/app/ai/assistant.cpp), the menu tabs it shows, and the skills it may use. Memory, keys, undo and cost limits stay
shared.

| Job | Animal, name | Instructions added | Menu tabs and skills | State |
|---|---|---|---|---|
| Main | Fennec, Fen | answers anything, hands over to the right job | all | planned |
| Mix | Bat, Nox | masking, balance, space; measure before changing | Mix, Dynamics | planned |
| Master | Owl, Oru | LUFS, true peak, tonal balance; small moves | Dynamics, loudness checks | planned |
| Arrange | Octopus, Otto | sections, transitions, automation | Arrange | planned |
| Write | Ibis, Djehu | chords, melody, bass, grooves in the song's key | Write | planned |
| Sound | Cat, Miu | instruments, presets, modulation | Sound | planned |
| Live | Jackal, Inpu | stage check: buffer, latency, overloads, controllers | none yet | Soon |

A helper never loses the Undo, the monthly stop or "analyse only when asked".

## Picks that change the build

team or one animal; the animal per job; drawn with tint, lines or white; when it moves; names; how you switch; what the Ask
button shows. Question ids are `assistant.<id>` in the SDK.

## Where the axolotl is used today

The Ask button (`drawAxolotl` in arrange/live_icons.cpp), behind the chat (`AxoBehind` in ai/screens.cpp), the greeting and
system prompt, the Settings card and About (frame/axolotl.cpp). The last two are Fortuan's card, not the assistant.
