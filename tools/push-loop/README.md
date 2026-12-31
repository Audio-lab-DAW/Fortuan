# A song file -> a loop for the Push's pads (Shapeshift)
`python song.py <file> <Push songs folder> [--start SECONDS] [--bars 4|8] [--bpm N] [--name NAME]`: finds the speed and beat 1, splits the song into
stems (Demucs htdemucs_ft), cuts them into parts and makes the variations. It ends with an error unless the parts add up to the song sample for sample
(44.1 kHz, 16 bit). The song and its loop stay on the computer: never put them in this repository, a build or a page.

Set up: `python3 -m venv v; v/bin/pip install torch demucs librosa soundfile scipy python-stretch pyloudnorm imageio-ffmpeg`. It downloads the models once.
One fixed speed is assumed. Tried on three songs, about 1.5 to 7 minutes each on 4 cores. Without a steady kick the drums stay in one part.
