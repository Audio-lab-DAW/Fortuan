# Hieroglyphs in Fortuan

Ilja, 28 Dec 2026: no loose single signs, but signs in groups and real sentences, the way Egyptians wrote. The look comes
first.

## How they are written
- Signs stand in **groups** that each fill a square. Flat signs (water, mouth, bread) go on top of each other, tall ones
  side by side, a tall one beside a small stack. A bird or a seated person mostly has a square of its own.
- There are no spaces between words and no small sign alone in a large empty place.
- People and animals look at the start of the line. The font's signs look left, so our rows read **from left to right**.
  Mirroring a whole row makes it read from right to left, which is also correct (and was more common).
- In one text every sign faces the same way.

## The sentences
`tools/native-app/hieroglyphs/sentences.txt` holds them. Each one stands in an ancient text, letter for letter, in the ORAEC
corpus (https://oraec.github.io, CC BY-SA 4.0); the file names the place. The corpus gives the signs one after another, so the
grouping is ours, by the rules above. No Egyptologist has checked it: say so when it is used in public.

| Where | Above the logo | Below the logo |
|---|---|---|
| Splash of the app | "Then I heard a thundering sound" | "I will wake your house with the harp" |
| Start of Fortuan OS | "I will wake your house with the harp" | "He makes millions into one" |

## Another sentence
1. Add a line to `sentences.txt`. Only take a sentence the corpus has; write its number down.
2. Choose it in `SPLASH` or `START` at the top of `set_signs.py`.
3. Run it with the font Noto Sans Egyptian Hieroglyphs (OFL):

       python3 tools/native-app/hieroglyphs/set_signs.py --font <font.ttf> splash native/app/res/splash
       python3 tools/native-app/hieroglyphs/set_signs.py --font <font.ttf> start tools/own-system/start/signs.png
