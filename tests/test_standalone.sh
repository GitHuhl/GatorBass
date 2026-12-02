#!/usr/bin/env bash
# The standalone app, without any audio or MIDI device: --render writes a playable WAV of the demo
# line; a preset saved with --save-preset and loaded with --preset renders identically to the same
# --set flags; bad arguments are rejected. Usage: test_standalone.sh <gatorbass> <scratch dir>
app=$1; dir=$2
check() { if [ "$2" = 0 ]; then echo "ok   $1"; else echo "FAIL $1: $3"; fi; }

"$app" --render "$dir/demo.wav" --seconds 3 2>/dev/null
python3 - "$dir/demo.wav" <<'PY'
import struct, sys, math, hashlib
d = open(sys.argv[1], 'rb').read()
ok = d[:4] == b'RIFF' and d[8:16] == b'WAVEfmt ' and struct.unpack('<HHI', d[20:28]) == (3, 2, 48000)
n = struct.unpack('<I', d[40:44])[0] // 4
s = struct.unpack('<%df' % n, d[44:44 + 4 * n])
peak = max(abs(x) for x in s); finite = all(math.isfinite(x) for x in s)
if ok and finite and 0.05 < peak < 1.0 and n == 3 * 48000 * 2: print("ok   standalone/render_wav")
else: print("FAIL standalone/render_wav: header %s, finite %s, peak %.3f, %d samples" % (ok, finite, peak, n))
print("hash standalone/render/demo " + hashlib.sha1(d).hexdigest()[:16])
PY

"$app" --set exciter=Slap --set mute=40 --set "string_set=Bass 5" --save-preset "$dir/p.gbp" 2>/dev/null
"$app" --preset "$dir/p.gbp" --render "$dir/a.wav" --seconds 1 2>/dev/null
"$app" --set exciter=Slap --set mute=40 --set "string_set=Bass 5" --render "$dir/b.wav" --seconds 1 2>/dev/null
cmp -s "$dir/a.wav" "$dir/b.wav"; check standalone/preset_round_trip $? "a saved+loaded preset renders differently from the same --set flags"
grep -q '^exciter=5$' "$dir/p.gbp"; check standalone/preset_text $? "the preset file doesn't hold exciter=5"

"$app" --set no_such_param=1 --render "$dir/x.wav" >/dev/null 2>&1; rc=$?
[ $rc = 2 ]; check standalone/rejects_bad_set $? "an unknown --set key exited with $rc, expected 2"
n=$("$app" --list-params | wc -l)
[ "$n" -ge 30 ]; check standalone/list_params $? "--list-params printed $n lines"

# Factory presets: each loads, and renders the demo audibly without clipping.
presets="$(dirname "$0")/../presets"
bad=""
for f in "$presets"/*.gbpreset; do
    "$app" --preset "$f" --render "$dir/f.wav" --seconds 2 2>/dev/null || { bad="$bad [$(basename "$f"): load]"; continue; }
    python3 - "$dir/f.wav" <<'PY' || bad="$bad [$(basename "$f"): level]"
import struct, sys, math
d = open(sys.argv[1], 'rb').read()[44:]
s = struct.unpack('<%df' % (len(d) // 4), d)
peak = max(abs(x) for x in s)
sys.exit(0 if all(math.isfinite(x) for x in s) and 0.02 < peak < 1.0 else 1)
PY
done
[ -z "$bad" ] && ls "$presets"/*.gbpreset >/dev/null 2>&1; check standalone/factory_presets $? "problems:$bad"
