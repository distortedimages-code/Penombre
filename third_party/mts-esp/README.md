# MTS-ESP (ODDSound)

Client and master libraries of [MTS-ESP](https://github.com/ODDSound/MTS-ESP), copied unchanged from commit
`f214739b8832e7f297cb9970d0c0efbf783f1462` (2026-02-04): `Client/libMTSClient.*` and `Master/libMTSMaster.*`.

Licence: 0BSD (zero-clause BSD), see `LICENSE` (© 2021 ODDSound Ltd.) — use, copy, modify and distribute for
any purpose, with or without fee, no attribution required. The notice is kept anyway.

Only the plugin uses it (`plugin/src/PluginProcessor.cpp`): Pénombre follows an MTS-ESP master when one is
present (and the local Accordage is 12-TET), or acts as the master when the `g.mts` parameter says so. The
libraries load the `libMTS` dynamic library at run time (installed by the MTS-ESP installers); without it every
call is a harmless no-op. See `docs/TUNING.md`.
