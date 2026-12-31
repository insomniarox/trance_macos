# Writes four seconds of a tone, for the tests of hearing on macOS: see
# captureHearsWhatPlays in music.cpp.
import math
import struct
import sys
import wave

RATE = 48000
with wave.open(sys.argv[1], "wb") as out:
    out.setparams((1, 2, RATE, 0, "NONE", ""))
    out.writeframes(b"".join(struct.pack("<h", int(12000 * math.sin(2 * math.pi * 440 * i / RATE)))
                             for i in range(4 * RATE)))
