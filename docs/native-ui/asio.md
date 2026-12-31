# ASIO on Windows

Files: `native/common/asio_host.*` (the drivers), `native/common/wasapi.cpp` (hands every call for an ASIO device over),
`native/app/core/sound_page.cpp` and `sound_rank.cpp` (Settings > Audio). Check: `native/tests/asio_check.cpp` with the pretend
driver `asio_fake.cpp`; it runs in native-ci's `windows` job, or under Wine; `tools/native-lab/engine_asio_test.py` plays the whole engine through it.

- **Path.** 421Thalamus renders on the driver's own real-time thread and its sound is written straight into the driver's
  buffer, in the driver's own sample format. No Windows mixer, no extra buffer, no resampling. Input comes from the same call. With upsampling chosen (off as it comes) the filters of `common/live_rate.h` run here: output up, input back down.
- **Devices.** Drivers come from HKLM\SOFTWARE\ASIO (64-bit ones whose file exists), uid `asio:{CLSID}`, transport `ASIO`. They
  are listed without being loaded; a driver is loaded when it is chosen. One ASIO card at a time: the output decides, the
  input comes along.
- **Ranks.** They stand in the ranked lists, unticked until chosen. "Use ASIO" appears when the card in use has its own driver; it
  puts that driver first. Drivers that go through Windows after all (ASIO4ALL, FlexASIO, FL Studio ASIO...) are never offered.
- **Safety.** Every driver call runs on one thread with a time limit. A driver that hangs or is unplugged leaves the list, and the
  ranks go to the next device. One that crashed Fortuan is not opened by itself at the next start. A silent driver is restarted.
- **Not supported.** DSD formats, two ASIO cards at once, 32-bit drivers.
- **Licence.** ASIO SDK 2.3.5, GPLv3 from its dual licence. Where the name ASIO is shown as a feature, the trademark sentence stands
  with it (the box in Settings, NOTICE.md).
- **Not proven yet.** No real ASIO driver or sound card was tried.
