#!/bin/sh
# Penombre — "Winds" renders: presets through the full engine (voice effects included) and the demonstrations of
# test_winds (dry), as MP3 192 kb/s in renders/winds_mp3/. Run from the repository root after building:
#   build/tools/penombre_test_winds only renders && sh tests/engines/winds/make_mp3.sh
set -e
mkdir -p renders/winds_mp3
build/tools/penombre_audition winds renders/winds_mp3 mp3
for f in build/winds_wav/demo_*.wav; do
    b=$(basename "$f" .wav)
    ffmpeg -loglevel error -y -i "$f" -codec:a libmp3lame -b:a 192k "renders/winds_mp3/winds_$b.mp3"
done
du -sh renders/winds_mp3
