# The framework map

How Fortuan is put together, on one screen. `map.json` is the only source; `build.py` makes two pages from it:
`map.html` for Ilja (built, planned, being built, goals and next steps) and `about.html`, the simple one that is meant for the About window later
(what is built, and what is coming, greyed and marked Soon; `about: false` keeps a box or wire off it).

## Keeping it current
Change `map.json` in the same pull request when you add, remove or rewire a part of the app, or when something planned gets built.
Then:

1. `python3 docs/framework-map/build.py` (it stops if a listed code folder is gone).
2. Republish `build/framework-map/map.html` to Ilja's map page: https://claude.ai/artifact/DXZxvN712tF9asqsoxPbEd
   and `about.html` to the About preview: https://claude.ai/artifact/LTarkbjeMeD5byqZWJPgwQ

"Being built" is read from the open pull requests each time the page is built. Plans (`next`, `status: planned`) are written by hand.
