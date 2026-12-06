# Pénombre

Synthétiseur / séquenceur algorithmique : un séquenceur génératif à six pistes (Euclide façon Torso T1, processus « Glass », jeu « Frahm », basse suiveuse), des voix physiques très organiques (piano feutre, archet, objets résonants, poly analogique, pédalier basse, ondes, chœur), un écho à bande interactif, la réverbération Clouds et quatre LFO assignables façon Torso S4.

Le même cœur C++17 (aucune dépendance) est compilé :

- en **plugin JUCE** : Standalone (APP), VST3, AU (macOS), LV2 (Linux) ;
- en **WebAssembly** (SIMD) pour la **version navigateur** (AudioWorklet).

---

## Architecture

```
core/src/
  dsp/          Dsp.h (filtres, enveloppes, lignes à retard…), Oversampler.h (FIR demi-bande Kaiser, 2×/4×)
  seq/          Harmony.*  — gammes, progressions (Glass, Pärt, Frahm, Reznor/Ross, Libre), mutations
                Sequencer.* — 4 algorithmes par piste, horloge à l’échantillon près
  engines/      Instrument.h + un fichier par moteur de voix
  fx/           TapeEcho, CloudsReverb (adaptée de Mutable Instruments), MasterBus
  mod/          Modulation.h — 4 LFO, 12 destinations chacun
  Params.h      registre unique des paramètres (moteur, APVTS JUCE, JSON web)
  Engine.*      graphe complet : séquenceur → voix suréchantillonnées → mixage → effets → bus master
  Scenes.*      scènes d’usine
plugin/         processeur et interface JUCE
web/            API C exportée, AudioWorklet, interface HTML/CSS/JS
tools/          penombre_render (rendu hors-ligne en WAV), test du séquenceur
tests/          tests et rendus de chaque moteur
```

Toutes les valeurs passent par un registre unique (`ParamLayout`). Les identifiants sont préfixés : `g.` (global), `t1.` à `t6.` (séquence), `t1.mix.` (mixage), `t1.<moteur>.` (voix), `fx.echo.`, `fx.rev.`, `fx.master.`, `lfo1.` à `lfo4.`. Le plugin JUCE, la version web et l’outil de rendu exposent donc exactement les mêmes réglages.

### Séquenceur

Chaque piste choisit un **algorithme** :

| Algorithme | Idée |
|---|---|
| **Euclide (T1)** | Pas / impulsions / rotation, répétitions avec rythme « balle qui rebondit » (temps, allure), voicing et styles d’arpège, hauteur / harmonie / phrase / mélodie, accents. |
| **Glass** | Figures arpégées sur l’accord courant et *processus additif / soustractif* : la figure grandit ou rétrécit note par note, se répète N fois par étape, avec voix croisées (3:2, 4:3, octave) et conduite des voix entre accords. |
| **Frahm** | Ostinato qui oscille entre deux notes de l’accord (intervalle de tierce à quinte), basse pédale, mélodie motivique dans un registre restreint, « houle » de vélocité, rubato, respirations et densité. |
| **Basse** | Lit les notes jouées par une autre piste et en dérive une basse (fondamentale, quinte, octaves, marche, pédale, contrepoint…) avec son propre rythme et du portamento. |

**Harmonie** : tonique et gamme (10 modes), style de progression, **nombre de changements de 1 à 8**, mesures par accord, variation et mutation (les cycles suivants se transforment peu à peu : relatif, sus, add9, renversements, emprunts). Le mode « accord au clavier » laisse un accord tenu au clavier remplacer la progression.

**Extraction de basse** : dans l’onglet *Mixage*, choisissez la piste à suivre et la piste de destination, puis cliquez sur « Extraire la basse ». La destination passe en algorithme *Basse* avec le pédalier *Minotaure*, à l’octave 2.

### Moteurs de voix

| Moteur | Inspiration | Principe |
|---|---|---|
| **Feutre** | piano feutre (Frahm) | marteau feutré non linéaire, cordes en guides d’onde couplées, table d’harmonie, bruits mécaniques |
| **Archet** | Friktion | modèle d’archet frottant (courbe de friction) sur guide d’onde, corps résonant |
| **Matière** | Objekt | excitateurs (maillet, souffle, archet) sur résonateurs modaux (bois, verre, métal, membrane) |
| **Poly 60** | Juno‑60 | DCO à BLEP, sub, bruit, filtre 4 pôles OTA modélisé, HPF, chorus BBD I/II/I+II |
| **Minotaure** | Taurus / Sirin | deux oscillateurs, filtre en échelle de transistors, glide, pédalier |
| **Ondes** | Ondes Martenot | ruban et touche d’intensité, diffuseurs (Principal, Palme, Métallique) |
| **Chœur** | machine à chœurs | voix formantiques multiples, voyelles, souffle, ensemble |

Chaque moteur choisit son facteur de suréchantillonnage (1×, 2× ou 4×) selon le réglage global *Qualité*. La décimation utilise des FIR demi-bande Kaiser (> 110 dB de réjection, réponse plate à 0,00 dB jusqu’à 21 kHz).

### Effets

- **Écho à bande** : vitesse de bande avec inertie du cabestan (ralentir, accélérer, arrêter), têtes multiples, réinjection saturante, **boucle** (la bande tourne sans nouvelle écriture), pleurage / scintillement, souffle et usure.
- **Réverbération Clouds** : la réverbération de Mutable Instruments Clouds (MIT, Émilie Gillet), adaptée en flottant avec modulation et prédélai.
- **Bus master** : correction douce, saturation légère et limiteur.

### Modulation (façon Torso S4)

Quatre LFO (sinus, triangle, rampes, carré, aléatoire, lissé, dérive), libres ou synchronisés au tempo. Pour assigner : armez un LFO (« Assigner LFO n »), puis tournez n’importe quel bouton. Le geste règle la profondeur, bipolaire, et un double‑clic retire l’assignation. Chaque LFO accepte 12 destinations. Les arcs de couleur montrent la plage modulée, et le point blanc la valeur instantanée.

---

## Compilation

Prérequis : CMake ≥ 3.22, un compilateur C++17 (Clang, GCC ou MSVC) et Ninja (conseillé).

### Plugin et application (JUCE)

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Penombre_All
```

JUCE est téléchargé automatiquement (FetchContent, tag 9.0.6). Pour utiliser une copie locale : `-DPENOMBRE_JUCE_DIR=/chemin/vers/JUCE`.

Les binaires sont produits dans `build/plugin/Penombre_artefacts/Release/` : `Standalone/`, `VST3/`, `LV2/` (Linux) et `AU/` (macOS).

- **macOS (AU + VST3 + APP)** : `cmake -B build -G Xcode` puis compilez la cible `Penombre_All`. L’AU exige macOS et Xcode.
- **Windows** : `cmake -B build -G "Visual Studio 17 2022"`.
- **Linux** : installez les dépendances JUCE (`libasound2-dev libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl1-mesa-dev`).

Sans JUCE, le cœur seul et les outils se compilent avec `-DPENOMBRE_BUILD_PLUGIN=OFF`.

### Version navigateur

```bash
source /chemin/vers/emsdk/emsdk_env.sh
./web/build.sh
```

Le dossier `web/dist/` (index.html, app.js, worklet.js, style.css, penombre.wasm) se sert tel quel depuis n’importe quel serveur statique, par exemple `python3 -m http.server -d web/dist`. Il faut un navigateur récent avec AudioWorklet et WebAssembly SIMD (Chrome, Edge, Firefox, Safari 16.4+).

Raccourcis : clavier A W S E D F T G Y H U J K, Z/X pour l’octave, Espace pour la lecture. Le MIDI externe est pris en charge via Web MIDI quand le navigateur l’autorise.

### Rendu hors-ligne

```bash
./build/tools/penombre_render demo.wav 60                     # scène par défaut, 60 s
./build/tools/penombre_render demo.wav 30 g.style=1 g.changes=8 t1.mix.engine=2
./build/tools/penombre_render --list                          # tous les identifiants
```

---

## Notes et licences

- **Partitions** : aucune partition protégée n’a été copiée ni reproduite. Les algorithmes « Glass » et « Frahm » encodent des **procédés stylistiques généraux** (processus additifs, arpèges en boucle, ostinatos oscillants, pédales, houle dynamique, rubato…), et les progressions sont des tournures harmoniques génériques.
- **Chœur** : le modèle de voix du « MIFM1 » n’était pas disponible ici. Le moteur *Chœur* est donc un nouveau modèle formantique écrit pour Pénombre.
- **Marques** : Torso, Reason Studios (Friktion, Objekt), Roland (Juno‑60), Moog (Taurus, Sirin) et Mutable Instruments sont des marques de leurs propriétaires. Pénombre s’en inspire musicalement, sans affiliation, et n’en reprend aucun code ni échantillon propriétaire.
- **JUCE** est sous double licence AGPLv3 / commerciale. Distribuer le plugin en sources fermées nécessite une licence JUCE.
- **Clouds** (Mutable Instruments, Émilie Gillet) est sous licence MIT. La notice d’origine est conservée dans `third_party/clouds/`.
- Code de Pénombre : à vous de choisir la licence (compatible AGPLv3 si vous distribuez avec JUCE sous AGPL).
