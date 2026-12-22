#!/bin/sh
# Penombre — "Resonators": demonstrations (build/resonators_wav/demo_*.wav, written by penombre_test_resonators renders)
# to MP3 192 kb/s in renders/resonators_mp3/, each normalised to -3 dBFS peak (the files are dry: no voice effects).
# Run from the repository root. The presets are rendered by: build/tools/penombre_audition resonators renders/resonators_mp3 mp3
set -e
mkdir -p renders/resonators_mp3
for f in build/resonators_wav/demo_*.wav; do
    b=$(basename "$f" .wav)
    g=$(ffmpeg -hide_banner -i "$f" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-*[0-9.]*\) dB.*/\1/p')
    gain=$(python3 -c "print(-3.0 - float('$g'))")
    ffmpeg -loglevel error -y -i "$f" -af "volume=${gain}dB" -codec:a libmp3lame -b:a 192k "renders/resonators_mp3/$b.mp3"
    echo "$b: peak $g dBFS -> -3 dBFS"
done
