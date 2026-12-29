#!/usr/bin/env bash
# Tests the announcer: what it says when, and that it is heard. Its sound goes to a file, not to the speakers.
set -euo pipefail
HERE="$(dirname "$(readlink -f "$0")")"; T="$(mktemp -d)"; trap 'rm -r "$T"' EXIT
"$HERE/build/announcertest"
printf '[general]\ndrivers = wave\nchannels = mono\nfrequency = 22050\n[wave]\nfile = %s/out.wav\n' "$T" > "$T/al.conf"
mkdir "$T/pack"		# Two tones, one as 24 bits in stereo and quiet, and no sound at all.
ffmpeg -v error -f lavfi -i "sine=f=700:r=48000:d=1.2,tremolo=f=5" -af volume=0.1 -ac 2 -c:a pcm_s24le "$T/pack/Weapons-2.wav"
ffmpeg -v error -f lavfi -i "sine=f=1100:r=44100:d=0.8,tremolo=f=7" -c:a pcm_f32le "$T/pack/turrets.wav"
head -c 5000 /dev/urandom > "$T/pack/shields-up.wav"
PACK="$T/pack" ALSOFT_CONF="$T/al.conf" ALSOFT_DRIVERS=wave timeout 30 "$HERE/build/announcertest" play
for c in tactical/missile tactical/weapons ship/shields-up comic/alert-yellow comic/hull-10 ship/hull-10 droid/online overmind/combat-over~2; do
	"$HERE/build/announcertest" "${c%/*}" "${c#*/}" "$T/${c/\//_}.raw"
done
python3 -I - "$T" "$HERE/voices" <<'P'
import glob, os, struct, sys, wave
import numpy as np
folder, voices = sys.argv[1:]
raw = open(folder + "/out.wav", "rb").read()
at = raw.index(b"fmt "); kind, ch, rate = struct.unpack("<HHI", raw[at+8:at+16]); bits = struct.unpack("<H", raw[at+22:at+24])[0]
data = raw[raw.index(b"data")+8:]
x = np.frombuffer(data[:len(data)//(bits//8)*(bits//8)], np.float32 if bits == 32 else np.int16).astype(float)[::ch]
clip = lambda name: np.fromfile("%s/%s.raw" % (folder, name.replace("/", "_")), np.int16).astype(float)
def find(x, c):
    m = 1 << int(np.ceil(np.log2(len(x) + len(c))))
    corr = np.fft.irfft(np.fft.rfft(x, m) * np.conj(np.fft.rfft(c, m)), m)[:len(x)]
    k = int(np.argmax(corr)); part = x[k:k+len(c)]
    return k, corr[k] / (np.linalg.norm(part) * np.linalg.norm(c[:len(part)]) + 1e-9)
bad = 0; last = -1; starts = {}
for name, said in (("tactical/missile", 1), ("tactical/weapons", 1), ("ship/shields-up", 1), ("comic/alert-yellow", 1), ("comic/hull-10", 1), ("ship/hull-10", 0)):
    c = clip(name)
    k, like = find(x, c[:int(1.2 * rate)] if name == "comic/alert-yellow" else c)
    heard = like > .9; ok = heard == bool(said) and (not heard or k > last); bad += not ok
    if heard: last = starts[name] = k
    print("%s  %s: %s" % ("ok  " if ok else "BAD ", name, "heard at %.2f s, likeness %.2f" % (k / rate, like) if heard else "not heard"))
if "comic/hull-10" in starts and "comic/alert-yellow" in starts:
    gap = (starts["comic/hull-10"] - starts["comic/alert-yellow"]) / rate; ok = gap < 2 < len(clip("comic/alert-yellow")) / rate; bad += not ok
    print("%s  the joke of %.1f s was cut off after %.1f s" % ("ok  " if ok else "BAD ", len(clip("comic/alert-yellow")) / rate, gap))
spec = lambda hz: np.abs(np.convolve(x * np.exp(-2j * np.pi * hz * np.arange(len(x)) / rate), np.ones(rate // 20) / (rate // 20), "same")) > np.abs(x).max() * .02
for name, hz, seconds in (("weapons", 700, 1.2), ("turrets", 1100, .8)):
    after = spec(hz).nonzero()[0]; after = after[after > starts.get("comic/hull-10", 0) + 4 * rate]
    long = (after[-1] - after[0]) / rate if len(after) else 0
    ok = abs(long - seconds) < .25 and (name == "weapons" or after[0] > ends); bad += not ok
    ends = after[-1] - rate // 20 if len(after) else 0
    print("%s  the pack's %s: heard for %.2f of %.1f s" % ("ok  " if ok else "BAD ", name, long, seconds))
for name in ("droid/online", "overmind/combat-over~2", "comic/hull-10"):		# Unpacked as it was recorded.
    listen = "%s/listen-%s.wav" % (voices, name.split("/")[0])
    if os.path.exists(listen):
        with wave.open(listen) as w: whole = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float)
        like = find(whole, clip(name))[1]; bad += like < .99
        print("%s  %s against the recording: %.4f" % ("ok  " if like >= .99 else "BAD ", name, like))
print(bad, "bad"); sys.exit(bad != 0)
P
