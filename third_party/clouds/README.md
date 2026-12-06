# Mutable Instruments Clouds — reverb (port)

Source: Mutable Instruments Eurorack firmware, `clouds/dsp/fx/` and `stmlib/dsp/`,
by Emilie Gillet, MIT licence (see `LICENSE`; the original notice is kept at the top
of every file). Used by `core/src/fx/CloudsReverb.{h,cpp}` (Penombre effect "Réverbe").

## What was ported

| File | Origin | Contents |
|---|---|---|
| `fx_engine.h` | `clouds/dsp/fx/fx_engine.h` | shared circular delay memory, `Context` (Read / Write / WriteAllPass / Lp / Hp / Interpolate), LFOs |
| `reverb.h` | `clouds/dsp/fx/reverb.h` | the Griesinger/Dattorro-style reverb: 4 input diffusers, 2-branch tank with damping and modulated allpasses |
| `pitch_shifter.h` | `clouds/dsp/fx/pitch_shifter.h` | two-tap crossfading delay pitch shifter (used for the shimmer feedback) |
| `cosine_oscillator.h` | `stmlib/dsp/cosine_oscillator.h` | recursive cosine LFO (same algorithm and "approximate" coefficient) |

The signal flow, delay lengths, coefficients, tap positions and processing order of the
reverb are those of the original.

## What changed

- **Sample rate**: Clouds runs at 32 kHz. Every delay length, tap and modulation depth is
  multiplied by `sample_rate / 32000` at `Init()`, so delay times (and RT60) are the same at
  any rate. The damping low-pass coefficient is still given "at 32 kHz" and converted
  (`pole^(32000 / sr)`) so the cutoff frequency is preserved.
- **Memory**: float storage only (the 12/16-bit compressed formats are gone); delay lines are
  reserved at run time instead of compile-time `Reserve<>` type lists. Modulated lines reserve
  extra history so modulation depths up to 2x the original stay inside their own memory.
- **LFOs**: rates given in Hz and ticked every sample (the original ticked them every 32
  samples). With the approximate coefficient the effective rates match the original
  (~0.45 Hz and ~0.27 Hz for the nominal 0.5 / 0.3 Hz). Oscillator state in double precision.
- **API**: per-sample `Process(in, &left, &right)` with a mono input and a 100 % wet stereo
  output (Clouds mixed dry/wet with `amount`); `set_modulation()` scales the LFO depth
  (1 = original). The pitch shifter processes one channel.
- **Robustness**: values written to delay memory are flushed to zero below 1e-20 (no
  denormals on WebAssembly). No stmlib dependency, no macros (`TAIL` is `kTail`), namespace
  `pnb::clouds`.

Pre-delay, input colour, stereo width, shimmer, freeze and level handling live in the
Penombre wrapper (`core/src/fx/CloudsReverb.cpp`), not in these files.
