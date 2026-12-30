# The control language

What a control looks like says what it does. Ilja's picks of 28 December 2026
(`KS6 CH7 ST2 GR4 GC2 SZ2 IC2 PG2 PF3 LS3`); the full rule sheet with who decided what is
`control-language/rules.md` in the project's files, the drawn page https://claude.ai/artifact/Hpa5fkv2B4dSmUtFrM3F3s.
This page says how the app does it. `controls.md` has the dials and sliders themselves.

## Kinds of button

| What it does | Look | In code |
|---|---|---|
| One of a few | One black well, a short mark under every option; the chosen one tinted, its mark longer and in colour | `ui::drawChoiceCell`, used by `ChoiceStrip` (devices, in the device's colour), `SegRow`, `Slider::Blocks` with `options`, `FaceButton::Choice` (the accent) |
| On or off, about how you work | A tick box with its name | `FaceButton::Tick`, `Toggle` |
| On or off, changes the sound | A small slide switch with its name, blue when on (Ilja's picks KS8 and SW1, 30 Dec 2026) | `FaceButton::Switch`, `drawSwitch` |
| On or off, belonging to the slider or choice beside it in the same row | A square button, blue when on | `Button`; `ticks()` in devices/panel.cpp decides |
| For listening only | A square button, blue when on, never a capsule | `Button`, in the listening strip |
| Does something once | A square button that never stays lit. One that sets a dial (Learn) has a small corner at its top right | `Button` |

Never draw an own row of choices: draw the well, then `drawChoiceCell` for each option, and the words `kChoiceLift` higher.

## Colour says the kind of value

`ui::ValueKind`, `ui::kindColor`: a **level** is amber, a **time** turquoise (blue means switched on), a **frequency or pitch** violet, any other
**amount** grey. `Dial::kind` and `Slider::kind` colour the arc, the bar and the number. For a device `ParamDef::kind()`
reads it from the unit; the speed of an LFO is a time. Only the lead, the control one starts with (`key!`), keeps the
device's own colour. A plug-in's dials have no kind. A slider's handle is one light block, whatever it sets.

## Groups and steps, in a design line (devices/design.h)

| Mark | Means |
|---|---|
| `Name: ...` | A group: one thin grey outline. The standard |
| `_Name: ...` | A lighter ground in place of the outline. Rare: around black wells, one per device |
| `1 Name: ...` | A step: its title is a ribbon that points to the next one, its number in front. Only what is done in that order, six at most. A group without a number is no step |
| `$Listen: c:listen c:@compare c:@diff` | The listening buttons, in one strip along the foot, on every tab |

- The strip is for a device with more to listen with than Delta (hear only what it changes; called Difference until 30 Dec 2026). Delta then leaves the side rail; it comes back
  there while the parameters are hidden, so that what is heard can always be ended.
- `@compare` is Alt + click on the power button (off at the same loudness), `@diff` is Delta.
- `@listen` is the Limiter's own cell: Match, and Dry with its `=` joined to it by a line. Only heard, never saved or
  exported (`devices/listen_keys.h`).
- The Compressor is the model: `1 Catch | 2 Shape | 3 Level | Side chain | $Listen`.

## Not built yet

A tray, a group's own colour, the red warning outline, the small pictures
beside a parameter's name. The other devices have the outlines, the ticks and the colours; numbers come one device at a time.
