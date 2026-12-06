# Penombre — brief commun pour les moteurs sonores et effets

Penombre est un synthé/séquenceur algorithmique (JUCE : Standalone/VST3/AU + version navigateur WASM).
Le cœur DSP est du C++17 pur, sans dépendance, dans `/home/user/Penombre/core/src`.
L'objectif sonore est **organique, intime, très réaliste**, qualité « ultime ».

## À lire avant de coder
- `core/src/dsp/Dsp.h` — briques DSP (filtres TPT/SVF, biquad, ADSR, DelayLine Hermite, PolyBLEP, Rng, fastTanh…)
- `core/src/dsp/Oversampler.h` — FIR demi-bande 2×/4× (**une instance par canal ET par sens** : ne pas partager un objet entre upsample et downsample)
- `core/src/Params.h` — registre des paramètres (`ParamBuilder`)
- `core/src/engines/Instrument.h` — interface des moteurs ; `core/src/fx/Effect.h` — interface des effets
- `tests/TestUtil.h` — écriture WAV float32, paramètres par défaut, statistiques, chrono

Ne modifiez **aucun** de ces fichiers partagés. Si vous avez besoin d'un utilitaire, mettez-le dans vos propres fichiers
(namespace `pnb`, de préférence un sous-namespace propre au moteur, ex. `pnb::archet`).
Ne touchez qu'aux fichiers qui vous sont attribués.

## Conventions
- Classe dans `namespace pnb`, dérivant de `pnb::Instrument` (ou `pnb::StereoEffect`), avec :
  - `static constexpr const char* kId` (ascii minuscule, ex. `"archet"`) et `kName` (affichage UTF-8, ex. `"Archet"`)
  - `static void addParams(ParamBuilder& b);` qui enregistre les paramètres **dans un ordre fixe**.
    Le builder préfixe déjà l'id (ex. `t3.archet.`) : passez seulement l'id local court en ascii (`"pressure"`).
    Les noms affichés sont **en français**, courts (≤ 12 caractères, accents UTF-8 autorisés).
    Utilisez `b.setSection("…")` pour regrouper visuellement (sections en français).
    `f/i/choice/toggle` renvoient l'index LOCAL : déclarez un `enum` dans le même ordre et vérifiez-le.
  - `setParams(const float* p)` reçoit la tranche de valeurs *plain* (déjà dénormalisées) dans cet ordre,
    appelée à chaque bloc de contrôle (≤ 32 échantillons hôte). Doit être peu coûteuse (recalculer les coefficients seulement si ça change, lisser ce qui crée du zipper).
  - Pas de paramètre de volume général du moteur : la piste a déjà niveau/pan/envois. 12 à 26 paramètres par moteur.
  - Un paramètre `Modèle` (choice) en premier quand c'est pertinent, pour des caractères préréglés.
- Temps réel : aucune allocation / verrou / I/O dans `setParams`, `noteOn`, `noteOff`, `process`. Tout est pré-alloué dans `prepare`.
- `process` **ajoute** dans les buffers de sortie (l'appelant les efface).
- Le taux d'échantillonnage reçu par `prepare` est le taux **interne** (hôte × facteur d'oversampling que vous demandez via `oversampling(quality)` : 0 = éco, 1 = haute, 2 = ultra).
  Le moteur doit fonctionner et rester accordé de 44,1 kHz à 384 kHz internes.
- Dénormaux : l'hôte x86 active FTZ, mais **pas en WebAssembly** → utilisez `flushDenorm` dans les boucles de rétroaction / résonateurs à longue décroissance.
- Calibrage : une note seule, vélocité 0,8 → crête ≈ −12 dBFS (±3 dB). Un accord de 4 notes ne doit pas dépasser ≈ −3 dBFS.
- Notes en float (MIDI, microtonal possible), vélocité 0..1. Moteurs mono : priorité dernière note + legato.
- `isSilent()` doit devenir vrai quand plus rien ne sonne (économie CPU).
- Doit compiler **sans warning** avec `g++ -std=c++17 -O2 -Wall -Wextra` et `clang++`, et rester portable vers Emscripten
  (pas d'intrinsics directes, pas de threads, pas d'exceptions nécessaires).
- Performance : code « SoA » vectorisable pour les bancs de résonateurs ; viser < 1,5 % d'un cœur par voix à 48 kHz.

## Tests (obligatoires)
- Écrire `tests/engines/test_<id>.cpp` qui rend plusieurs scènes musicales réalistes (notes isolées sur la tessiture,
  accords, legato, vélocités, balayages de paramètres extrêmes) dans `/home/user/Penombre/renders/<id>_*.wav` à **48 kHz**
  (si vous demandez de l'oversampling, rendez au taux interne puis redescendez avec `pnb::Oversampler`).
- Compiler dans votre propre dossier `/tmp/claude-0/s/725315176175/scratchpad/<id>/`, ex. :
  `g++ -std=c++17 -O2 -Wall -Wextra -I/home/user/Penombre tests/engines/test_<id>.cpp core/src/engines/<Fichier>.cpp -o …`
- Vérifier objectivement (vous ne pouvez pas écouter) : sorties finies, crêtes/RMS/DC, justesse (erreur en cents mesurée
  par analyse spectrale), décroissances, contenu spectral et aliasing, stabilité aux extrêmes, facteur temps réel en polyphonie.
  `python3` + `numpy` sont disponibles (`pip install scipy` si besoin) pour l'analyse.
- Itérer jusqu'à ce que les mesures correspondent à l'instrument réel visé.

## Rapport final (concis)
Fichiers créés, liste des paramètres (id / nom / plage / défaut), mesures (niveaux, justesse, CPU), limites connues.
