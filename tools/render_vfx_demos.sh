#!/bin/bash
# Voice-effect demonstrations: the Mallets engine (celesta) alone on track 1, global sends off, 12 s each.
set -e
W="$(cd "$(dirname "$0")/.." && pwd)"
R=$W/build/tools/penombre_render
OUT=$W/renders/vfx_mp3
TMP=${TMPDIR:-/tmp}/penombre_vfx_demos
mkdir -p $OUT $TMP
BASE="irdir=none t2.mute=1 t3.mute=1 t4.mute=1 t5.mute=1 t6.mute=1 t1.mix.engine=4 t1.mix.echo=0 t1.mix.reverb=0 t1.mix.space=0 t1.mix.level=-2 g.tempo=84"
CEL="t1.lames.model=2"
KAL="t1.lames.model=4"
GLASS="t1.lames.model=9"
render() {  # name seconds params...
  local name=$1 secs=$2; shift 2
  nice $R $TMP/$name.wav $secs $BASE "$@" > $TMP/$name.log 2>&1
  grep -E "peak" $TMP/$name.log | sed "s|$TMP/||"
  ffmpeg -loglevel error -y -i $TMP/$name.wav -codec:a libmp3lame -b:a 192k $OUT/$name.mp3
}
render 00_dry_celesta 12 $CEL
render 01_reverb_plate 14 $CEL t1.vfx.reverb=1 t1.vfx.rvdecay=2.4 t1.vfx.rvmix=35 t1.vfx.rvpredelay=10
render 02_reverb_hall 14 $CEL t1.vfx.reverb=2 t1.vfx.rvdecay=3.2 t1.vfx.rvmix=38 t1.vfx.rvpredelay=24
render 03_reverb_chamber 14 $CEL t1.vfx.reverb=3 t1.vfx.rvdecay=1.6 t1.vfx.rvmix=32
render 04_reverb_wood_room 14 $CEL t1.vfx.reverb=4 t1.vfx.rvdecay=0.8 t1.vfx.rvmix=34 t1.vfx.rvpredelay=4
render 05_reverb_cloud 18 $CEL t1.vfx.reverb=5 t1.vfx.rvdecay=12 t1.vfx.rvmix=48 t1.vfx.rvsize=70 t1.vfx.rvmod=45
render 06_reverb_shimmer 18 $CEL t1.vfx.reverb=6 t1.vfx.rvdecay=7 t1.vfx.rvmix=42 t1.vfx.rvdamp=50
render 07_reverb_spring 14 $KAL t1.vfx.reverb=7 t1.vfx.rvdecay=2.6 t1.vfx.rvmix=38
render 10_dry_glasses 12 $GLASS
render 11_chorus_I 12 $GLASS t1.vfx.chorus=1 t1.vfx.chrate=0.5 t1.vfx.chdepth=60 t1.vfx.chmix=50
render 12_chorus_II 12 $GLASS t1.vfx.chorus=2 t1.vfx.chrate=0.8 t1.vfx.chdepth=55 t1.vfx.chmix=50
render 13_chorus_ensemble 12 $GLASS t1.vfx.chorus=3 t1.vfx.chrate=0.6 t1.vfx.chdepth=60 t1.vfx.chmix=60
render 14_chorus_dimension 12 $GLASS t1.vfx.chorus=4 t1.vfx.chrate=0.5 t1.vfx.chdepth=60 t1.vfx.chmix=55
render 15_chorus_vibrato 12 $GLASS t1.vfx.chorus=5 t1.vfx.chrate=5 t1.vfx.chdepth=35
render 21_colour_tape 12 $CEL t1.vfx.color=1 t1.vfx.coloramt=70 t1.vfx.colorrate=50
render 22_colour_dust 12 $CEL t1.vfx.color=2 t1.vfx.coloramt=70 t1.vfx.colorrate=30
render 23_colour_rotary_slow_to_fast 16 $GLASS t1.vfx.color=3 t1.vfx.coloramt=100 t1.vfx.colorrate=25 mod1:t1.vfx.colorrate=0.5 lfo1.sync=0 lfo1.rate=0.06 lfo1.shape=1
render 24_colour_tremolo 12 $GLASS t1.vfx.color=4 t1.vfx.coloramt=70 t1.vfx.colorrate=55
render 25_colour_halo 16 $CEL t1.vfx.color=5 t1.vfx.coloramt=80 t1.vfx.colorrate=60
render 26_colour_swell 16 $CEL t1.vfx.color=6 t1.vfx.coloramt=80 t1.vfx.colorrate=45
render 30_chain_tape_ensemble_cloud 18 $GLASS t1.vfx.color=1 t1.vfx.coloramt=45 t1.vfx.chorus=3 t1.vfx.chmix=45 t1.vfx.reverb=5 t1.vfx.rvdecay=9 t1.vfx.rvmix=45
render 31_chain_halo_plate 16 $CEL t1.vfx.color=5 t1.vfx.coloramt=60 t1.vfx.reverb=1 t1.vfx.rvdecay=2.8 t1.vfx.rvmix=35
ls -la $OUT
