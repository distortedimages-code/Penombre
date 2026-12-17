# Démonstrations des effets de voix

Rendus par `tools/render_vfx_demos.sh` (outil `penombre_render`, 48 kHz, puis MP3 192 kb/s). Source : le moteur
Mallets seul sur la piste 1 (célesta `t1.lames.model=2`, kalimba `=4` pour le ressort, verres `=9` pour les chorus,
la cabine et le trémolo), motif par défaut à 84 BPM, départs vers l'écho, la réverbération et l'espace globaux
coupés : on n'entend que les effets de voix (docs/VOICE_FX.md).

| Fichier | Réglages (`t1.vfx.*`) |
|---|---|
| `00_dry_celesta`, `10_dry_glasses` | aucun (références) |
| `01_reverb_plate` | reverb=1 rvdecay=2.4 rvmix=35 rvpredelay=10 |
| `02_reverb_hall` | reverb=2 rvdecay=3.2 rvmix=38 rvpredelay=24 |
| `03_reverb_chamber` | reverb=3 rvdecay=1.6 rvmix=32 |
| `04_reverb_wood_room` | reverb=4 rvdecay=0.8 rvmix=34 rvpredelay=4 |
| `05_reverb_cloud` | reverb=5 rvdecay=12 rvmix=48 rvsize=70 rvmod=45 |
| `06_reverb_shimmer` | reverb=6 rvdecay=7 rvmix=42 rvdamp=50 |
| `07_reverb_spring` | reverb=7 rvdecay=2.6 rvmix=38 (kalimba) |
| `11_chorus_I` | chorus=1 chrate=0.5 chdepth=60 chmix=50 |
| `12_chorus_II` | chorus=2 chrate=0.8 chdepth=55 chmix=50 |
| `13_chorus_ensemble` | chorus=3 chrate=0.6 chdepth=60 chmix=60 |
| `14_chorus_dimension` | chorus=4 chrate=0.5 chdepth=60 chmix=55 |
| `15_chorus_vibrato` | chorus=5 chrate=5 chdepth=35 |
| `21_colour_tape` | color=1 coloramt=70 colorrate=50 |
| `22_colour_dust` | color=2 coloramt=70 colorrate=30 |
| `23_colour_rotary_slow_to_fast` | color=3 coloramt=100 colorrate=25, LFO 1 (0,06 Hz) ±50 % sur colorrate : lent → rapide → lent |
| `24_colour_tremolo` | color=4 coloramt=70 colorrate=55 |
| `25_colour_halo` | color=5 coloramt=80 colorrate=60 |
| `26_colour_swell` | color=6 coloramt=80 colorrate=45 |
| `30_chain_tape_ensemble_cloud` | color=1 coloramt=45 chorus=3 chmix=45 reverb=5 rvdecay=9 rvmix=45 (verres) |
| `31_chain_halo_plate` | color=5 coloramt=60 reverb=1 rvdecay=2.8 rvmix=35 |

Les moteurs de nouvelle génération n'étaient pas encore livrés : ces rendus montrent les effets, pas les presets.
