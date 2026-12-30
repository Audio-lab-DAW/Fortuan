# Fortuan OS: the web

Ilja's pick, 27 Dec 2026: Firefox, opened by a Web button, as a window on top of Fortuan that moves,
resizes, goes away and fills the screen like a window on a Mac. The small video is only the picture; what controls it comes
with the pointer. It floats by itself when the window is put away while something plays, and its X stops it.

| Part | Where |
|---|---|
| Firefox, unchanged and the newest | `fortuan-system/web-get` fetches Mozilla's own package on the first press and checks its signature. Not in the image |
| Start, show, close, pause | `fortuan-system/web`, run as the user service `fortuan-web.service` |
| Look of the window and the small video | `usr/share/fortuan-web/profile`: `userChrome.css`, `user.js`. Firefox's own settings; nothing in it is changed |
| Round corners, state for the button | `programs/fortuan-web-window.c` |
| First page | `usr/share/fortuan-web/learn/index.html`. No script, nothing fetched |
| Button, volume, pause on Play, Live, downloads | `native/app/os/web.cpp` |
| Sound beside the song | `native/common/web_in.h` |

- **Sound.** Fortuan holds the sound card alone. The web gets a PulseAudio server of its own with one outlet, a named pipe
  (`$XDG_RUNTIME_DIR/fortuan-web/sound`), and no card. Fortuan reads the pipe at the pace of its card, after the master, so
  nothing of it gets into the song, a recording or a mix, and the clocks can not drift. The server tells Firefox how much is
  waiting in the pipe, so picture and sound stay together. "Record computer audio" records it, as on any Linux.
- **Below the music.** The service has nice 5, a small share of the processor and is the first to go when memory runs out.
  It is off while Live is on. The sound server has no real-time rights.
- **Small video.** Firefox does it itself: `enable-when-occluded` floats it when the window is minimised, and brings it back
  with the window. Its controls are one strip below, the X at the top left. The outer 15 pixels are Firefox's edge for
  pulling, so nothing to press may lie there. `fortuan-web-window` keeps the picture's shape while an edge is pulled
  (Firefox does not do that on X11). Its page takes no pictures but Firefox's own, so our icons are drawn as shapes (`clip-path`).
- **Window buttons.** The Mac's red, yellow and green, always in colour; the signs in them come with the pointer. Round
  corners (22.5 points: round the middle of the outermost button; the frame GTK draws has the bar's colour, `gtk.css`), and the top always stays (Ilja's pick WB1 WC1 WT1 VC2, 27 Dec).
- **Windows.** openbox puts a focused "fullscreen" window over everything, also over windows "above". So Fortuan fills the
  screen there as a maximized window without a frame. There is no compositor: corners are cut hard, without a shadow.
- **Downloads.** Sounds go to Samples, songs to Songs, a zip with sounds becomes a folder in Samples. A plug-in is added
  only after a card asked. The rest stays in Downloads.
- **Mozilla's rules** ([distribution policy](https://www.mozilla.org/en-US/foundation/trademarks/distribution-policy/)). Passing
  on Firefox with another first page or look needs Mozilla's written consent. So the image holds none: the first press fetches it
  from Mozilla into the home folder, and only our settings come with Fortuan OS. Never put Firefox, or its logo, into the image.
  No change in Firefox's own folder, and its first question (terms, data) stays for the user to answer.
- **Newer versions.** A minute after it started the web looks if there is a newer one, once a day; the next start takes it. Never
  back to an older one.
- **Not known yet:** how it runs on the real MacBook (video by the graphics card, trackpad, sharp text at its size).

Check: `test/start_test.py ... --only web`, and `fortuan_native_os_test`.
