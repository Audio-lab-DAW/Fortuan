# Pads through the mix (J3)

Shapeshift sends pads to the master effects by default. The Shapeshift window has a **Pads through the mix** switch. Turning it off sends pads directly to the listening output. The preference is kept on this computer.

Open Capture with **Mix** selected to keep or bounce a Shapeshift performance. Right-click a sound in Capture and choose **Bounce Live Mix…** to save that range as a stereo float WAV. **Keep as a Clip** still places captured sound in the song. The file receives the same post-effects mix as the master meter, before listening controls and click.

The deck joins the master after its fader, at the frames the audio callback consumes. This preserves the pad level with a clean master and lets pads share effects with project audio and monitored input. A partial quantum keeps its master input and sidechain keys. It processes only the samples the current callback consumes. This path adds no queue for the pads. Master effects keep their configured latency. Shapeshift shows the delay those devices report while pads play. Turning the setting off restores the direct path when that effect delay is unsuitable for a performance.

The regression uses a deterministic stereo source on the Deck's live audio entry point. It checks dry samples, metering, the captured WAV, master gain across uneven callback sizes, direct routing and a 10 ms compressor delay. The Mac build gate refused the local build with 40% free memory against its 45% threshold. The regression is wired into the existing engine CI through `alrestcheck`. Physical controller-to-speaker latency and sound on a real sound card require hardware checks. See `native/tests/rest_check.cpp`.
