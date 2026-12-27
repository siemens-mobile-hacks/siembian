#!/usr/bin/env python3
"""Write the media files of the high-level tests: a three-second tone as MP3, WAV and MIDI, and the camera picture."""
import array
import math
from pathlib import Path
import subprocess
import sys
import wave

WAV_RATE = 22050
MP3_RATE = 44100
SECONDS = 3
FREQUENCY = 700

out = Path(sys.argv[1])
samples = array.array("h", (int(3000 * math.sin(2 * math.pi * FREQUENCY * i / WAV_RATE))
	for i in range(WAV_RATE * SECONDS)))
with wave.open(str(out / "tone.wav"), "wb") as file:
	file.setnchannels(1)
	file.setsampwidth(2)
	file.setframerate(WAV_RATE)
	file.writeframes(samples.tobytes())
subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", out / "tone.wav", "-ac", "2", "-ar", str(MP3_RATE),
	"-b:a", "128k", out / "tone.mp3"], check=True)

# 100 ticks per quarter note at the default 120 quarters per minute make 200 ticks per second.
track = bytes([0, 0x90, 69, 90, 0x84, 0x58, 0x80, 69, 0, 0, 0xFF, 0x2F, 0])
header = b"MThd" + (6).to_bytes(4, "big") + bytes([0, 0, 0, 1, 0, 100])
(out / "tone.mid").write_bytes(header + b"MTrk" + len(track).to_bytes(4, "big") + track)

subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "color=red:320x480", "-f", "lavfi",
	"-i", "color=blue:320x480", "-filter_complex", "hstack", "-frames:v", "1", out / "camera.png"], check=True)
