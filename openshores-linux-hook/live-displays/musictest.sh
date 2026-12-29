#!/usr/bin/env bash
# Tests the background music: a tone for each situation, and which of them is heard when. Its sound goes to a file.
set -euo pipefail
HERE="$(dirname "$(readlink -f "$0")")"; T="$(mktemp -d)"; trap 'rm -r "$T"' EXIT
mkdir -p "$T/m/ship" "$T/m/combat" "$T/m/city"
tone() { ffmpeg -v error -f lavfi -i "sine=f=$1:r=$2:d=$3" -af "volume=$4" "${@:6}" "$T/m/$5"; }
tone 500 44100 60 7.2 ship/a.ogg -c:a libvorbis -ac 2
# With WAV=1 the MP3 is inside a WAV file, as some have it.
if [ -n "${WAV:-}" ]; then tone 900 48000 60 1.2 combat/a.wav -c:a libmp3lame -ac 2; else tone 900 48000 60 1.2 combat/a.mp3 -ac 2; fi
tone 1400 22050 2 7.2 city/a.flac -ac 1			# Short: it goes round without a gap.
tone 2000 48000 60 7.2 everywhere.wav -c:a pcm_s24le -ac 2
head -c 90000 /dev/urandom > "$T/m/city/junk.mp3"; echo no > "$T/m/ship/notes.txt"; : > "$T/m/ship/empty.ogg"
printf '[general]\ndrivers = wave\nchannels = stereo\nfrequency = 22050\n[wave]\nfile = %s/out.wav\n' "$T" > "$T/al.conf"
ALSOFT_CONF="$T/al.conf" ALSOFT_DRIVERS=wave LD_PRELOAD=libopenal.so.1 timeout 50 "$HERE/build/musictest" "$T/m"
python3 -I - "$T/out.wav" <<'P'
import struct, sys
import numpy as np
raw = open(sys.argv[1], "rb").read()
at = raw.index(b"fmt "); kind, ch, rate = struct.unpack("<HHI", raw[at+8:at+16]); bits = struct.unpack("<H", raw[at+22:at+24])[0]
data = raw[raw.index(b"data")+8:]
x = np.frombuffer(data[:len(data)//(bits//8)*(bits//8)], np.float32 if bits == 32 else np.int16).astype(float)
x = x[:len(x)//ch*ch].reshape(-1, ch)[:, 0]; x /= 1 if bits == 32 else 32768
n = rate // 10; m = len(x) // n; t = np.arange(n) / rate
hear = {hz: np.array([2 * abs(np.mean(x[i*n:i*n+n] * np.exp(-2j*np.pi*hz*t))) for i in range(m)]) for hz in (500, 900, 1400, 2000)}
bad = 0
def check(ok, what):
    global bad; bad += not ok; print("%s  %s" % ("ok  " if ok else "BAD ", what))
def level(hz, a, b): return hear[hz][int(a*10):int(b*10)]
print("        %.1f s recorded" % (m / 10))
for hz, a, b, name in ((500, 3, 3.4, "ship"), (900, 8, 12, "combat, a quiet file"), (500, 20, 23, "ship again"), (1400, 27.5, 29.5, "city, a file of 2 s"), (2000, 33.4, 34.8, "planet has none: what is for everywhere")):
    v = level(hz, a, b); others = max(level(o, a, b).max() for o in hear if o != hz)
    check(v.min() > .09 and v.max() < .2 and v.max() / v.min() < 1.25 and others < .01, "%s: %.3f to %.3f, others at most %.3f" % (name, v.min(), v.max(), others))
check(level(500, 4.2, 4.9).max() < level(500, 3, 3.4).min() * .5, "softer while something is said: %.3f" % level(500, 4.2, 4.9).max())
check(level(900, 6.9, 7.6).max() > .08, "combat starts within a second or so: %.3f" % level(900, 6.9, 7.6).max())
s = (hear[500] + hear[900] + hear[1400] + hear[2000])[30:348]
check(s.min() > .015, "never a silence between them: at least %.3f" % s.min())
jump = np.abs(np.diff(x)).max(); check(jump < .2, "no clicks: at most %.3f from one sample to the next" % jump)
print(bad, "bad"); sys.exit(bad != 0)
P
