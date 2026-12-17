#!/bin/sh
# Penombre - Voices: converts the renders (renders/voices_*.wav, written by build/tools/penombre_test_voices) to
# renders/voices_mp3/*.mp3 at 192 kbit/s. Run from the repository root.
set -e
mkdir -p renders/voices_mp3
for f in renders/voices_*.wav; do
    b=$(basename "$f" .wav)
    ffmpeg -loglevel error -y -i "$f" -b:a 192k "renders/voices_mp3/$b.mp3"
done
ls renders/voices_mp3 | wc -l
