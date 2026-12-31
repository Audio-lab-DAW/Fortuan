# The framework map

How Fortuan is put together, on one screen. `map.json` is the only source; `build.py` makes two pages from it:
`map.html` for Ilja (built, planned, being built, goals and next steps) and `about.html`, the simple one.
The app's About window shows that simple map under **How it works** (native/app/frame/about_map.cpp): `map.json` is compiled in, so a change
here reaches the app with its next version. The plan of the boxes is fixed in that file; names, sub-lines, lists and Soon come from the map.
Keep them short, they are on screen. An item with `about: false` stays off.

## Keeping it current
Change `map.json` in the same pull request when you add, remove or rewire a part of the app, or when something planned gets built.
Then:

1. `python3 docs/framework-map/build.py` (it stops if a listed code folder is gone).
2. Republish `build/framework-map/map.html` to Ilja's map page: https://claude.ai/artifact/DXZxvN712tF9asqsoxPbEd
   and `about.html` to the About preview: https://claude.ai/artifact/LTarkbjeMeD5byqZWJPgwQ

"Being built" is read from the open pull requests each time the page is built. Plans (`next`, `status: planned`) are written by hand.

The page has a fixed plan, so that lines never cross: what you play, the engine and what you hear on one line; your files, the song and the screen on
the line under it. `wires` say where a part goes when it is tapped. An item added to a column shows up in its group by itself.
