#!/usr/bin/env bash
# Builds web/dist/penombre.wasm from the shared C++ core (requires Emscripten: source emsdk_env.sh).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
OUT="$HERE/dist"
mkdir -p "$OUT"

SOURCES=$(find "$ROOT/core/src" -name '*.cpp' | sort)
if [ -d "$ROOT/third_party/clouds" ]; then
  SOURCES="$SOURCES $(find "$ROOT/third_party/clouds" -name '*.cpp' | sort)"
fi

EXPORTS='["_pnb_create","_pnb_out_l","_pnb_out_r","_pnb_process","_pnb_set_param","_pnb_get_param","_pnb_get_mod_norm","_pnb_to_norm","_pnb_to_plain","_pnb_note_on","_pnb_note_off","_pnb_all_off","_pnb_live_expr","_pnb_live_gesture","_pnb_set_drone","_pnb_set_mod","_pnb_get_mod","_pnb_clear_mods","_pnb_ui_frame","_pnb_ui_frame_size","_pnb_preview_track","_pnb_preview_serial","_pnb_preview","_pnb_preview_floats","_pnb_layout_json","_pnb_chords_json","_pnb_bass_json","_pnb_tuning_import","_pnb_tuning_clear","_pnb_tuning_version","_pnb_tuning_json","_pnb_key_pitch","_pnb_midi_pack","_pnb_midi_buf","_pnb_midi_resync","_pnb_set_impulse","_pnb_num_impulses","_pnb_malloc","_pnb_free"]'

em++ -std=c++17 -O3 -msimd128 -fno-exceptions -fno-rtti -fno-math-errno -ffp-contract=fast \
  -I"$ROOT/core/src" -I"$ROOT" -I"$ROOT/third_party" \
  $SOURCES "$HERE/src/wasm_api.cpp" \
  -sSTANDALONE_WASM=1 --no-entry \
  -sEXPORTED_FUNCTIONS="$EXPORTS" \
  -sINITIAL_MEMORY=128MB -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=1GB \
  -sFILESYSTEM=0 -sSUPPORT_LONGJMP=0 -sERROR_ON_UNDEFINED_SYMBOLS=1 \
  -o "$OUT/penombre.wasm"

cp "$HERE/index.html" "$HERE/app.js" "$HERE/worklet.js" "$HERE/style.css" "$OUT/"
rm -rf "$OUT/assets" && cp -r "$HERE/assets" "$OUT/assets"
# impulse responses (Espace rooms, Corps bodies), fetched by app.js as ir/<file> (relative URLs)
rm -rf "$OUT/ir" && mkdir -p "$OUT/ir" && cp "$ROOT"/assets/ir/*.flac "$ROOT/assets/ir/LICENCES.md" "$OUT/ir/"
ls -la "$OUT"
