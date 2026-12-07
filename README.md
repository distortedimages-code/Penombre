# Pénombre

Synthétiseur / séquenceur algorithmique : un séquenceur génératif à six pistes (Euclide façon Torso T1, processus « Glass », jeu « Frahm », basse suiveuse), des voix physiques très organiques (piano feutre, archet, objets résonants, poly analogique, pédalier basse, ondes, chœur), un écho à bande interactif, la réverbération Clouds et quatre LFO assignables façon Torso S4. Il joue dans 34 **accordages microtonaux** (tempéraments historiques, intonation juste, maqamat, makamlar, dastgah, ragas, gamelan, EDO, Bohlen–Pierce…) ou toute gamme **Scala** importée, et sert aussi de **séquenceur MIDI à six pistes** (MPE, MIDI Tuning Standard, horloge, MTS-ESP).

Le même cœur C++17 (aucune dépendance) est compilé :

- en **plugin JUCE** : Standalone (APP), VST3, AU (macOS), LV2 (Linux) ;
- en **WebAssembly** (SIMD) pour la **version navigateur** (AudioWorklet).

L’**interface « Instrument »** (HTML/CSS/JS, en anglais) est la même partout : le navigateur l’affiche directement, le plugin l’embarque dans une WebView JUCE (`juce::WebBrowserComponent`). Une façade minimale (6 pads de pistes, 8 encodeurs numérotés, 16 pas, pages, 4 LFO) et un écran OLED qui porte toute l’information. Elle s’adapte à l’écran : façade complète (ordinateur, iPad à l’horizontale), tablette à la verticale, téléphone en une colonne. Protocole interface ↔ moteur : `docs/UI_BRIDGE.md`.

---

## Architecture

```
core/src/
  dsp/          Dsp.h (filtres, enveloppes, lignes à retard…), Oversampler.h (FIR demi-bande Kaiser, 2×/4×)
  seq/          Harmony.*  — gammes, progressions (Glass, Pärt, Frahm, Reznor/Ross, Libre), mutations, en touches
                Sequencer.* — 4 algorithmes par piste, horloge à l’échantillon près
  tuning/       Tuning.*   — bibliothèque d’accordages, lecteurs Scala .scl/.kbm, touche → hauteur
  midi/         MidiOut.*  — sortie MIDI des pistes : canaux, MPE, MTS SysEx, horloge
  engines/      Instrument.h + un fichier par moteur de voix
  fx/           TapeEcho, CloudsReverb (adaptée de Mutable Instruments), MasterBus
  mod/          Modulation.h — 4 LFO, 12 destinations chacun
  Params.h      registre unique des paramètres (moteur, APVTS JUCE, JSON web)
  Engine.*      graphe complet : séquenceur → voix suréchantillonnées → mixage → effets → bus master
  Scenes.*      scènes d’usine
  UiJson.*      descriptions JSON partagées (paramètres, accords) pour l’interface
plugin/         processeur JUCE (MTS-ESP client / maître), WebEditor (interface web embarquée), ancienne interface native en secours
web/            interface (index.html, app.js, style.css, assets/), AudioWorklet, API C exportée (src/)
tools/          penombre_render (rendu hors-ligne en WAV), test du séquenceur
tests/          tests et rendus de chaque moteur, test_tuning (accordages, Scala, harmonie, MIDI)
third_party/    clouds (MIT), mts-esp (0BSD)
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

**Harmonie** : tonique et gamme (10 modes), accordage (voir plus bas), style de progression, **nombre de changements de 1 à 8**, mesures par accord, variation et mutation (les cycles suivants se transforment peu à peu : relatif, sus, add9, renversements, emprunts). Le mode « accord au clavier » laisse un accord tenu au clavier remplacer la progression.

**Extraction de basse** : dans l’onglet *Mixage*, choisissez la piste à suivre et la piste de destination, puis cliquez sur « Extraire la basse ». La destination passe en algorithme *Basse* avec le pédalier *Minotaure*, à l’octave 2.

### Moteurs de voix

Chaque moteur a **deux couches** (page *VOICE*) : la première montre ses 8 commandes principales, dont des **macros** qui déplacent plusieurs réglages à la fois (par exemple *Pression* du Friction : force et vitesse d'archet) ; *DETAIL ›* ouvre toutes les sections. Les macros sont neutres à 0 et s'ajoutent aux réglages de détail, comme un LFO tenu. Le nom du moteur, en haut de l'écran, ouvre le menu des moteurs. Les pads du bas servent à essayer le son : *Hold* (l'accord en cours sonne), octave, notes de la gamme. Sur *Friction*, l'écran montre la corde : la frotter du doigt joue l'archet.

| Moteur | Inspiration | Principe |
|---|---|---|
| **Feutre** | piano feutre (Frahm) | marteau feutré non linéaire, cordes en guides d’onde couplées, table d’harmonie, bruits mécaniques |
| **Archet** | Friktion | modèle d’archet frottant (courbe de friction) sur guide d’onde, corps résonant |
| **Friction** | Friktion, Osmose, Chromaphone, Elements | corde raide en forme modale ; archet à crins souples (1 ou 3 points en *Ultra*), doigt, chevalet couplé dans les deux sens au corps, marteau feutré : tous les contacts sont résolus sans itération avec un bilan d’énergie garanti ; colophane thermique (d’après Woodhouse) ; flageolets, glissés, loup ; cordes sympathiques accordées sur l’accord en cours ; excitateurs **archet, pincé (doigt → plectre), frappé, souffle, entrée audio** ; voir `docs/friction/` |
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

Quatre LFO (sinus, triangle, rampes, carré, aléatoire, lissé, dérive), libres ou synchronisés au tempo. Pour assigner : touchez un pad LFO (il clignote), puis tournez n’importe quel encodeur, sur n’importe quelle page. Le geste règle la profondeur, bipolaire ; un double‑clic retire l’assignation ; re-toucher le pad ou Échap désarme. Chaque LFO accepte 12 destinations. Les arcs de couleur autour des encodeurs montrent la plage modulée, et la LED blanche la valeur instantanée.

### Expression

- **MPE** (plugin et Web MIDI) : pression, glissé (CC74) et pitch bend par note, aftertouch polyphonique, transmis aux voix (`Instrument::noteExpression`).
- **Archet tactile** (moteur *Friction*, page *VOICE*) : frottez la corde affichée — vitesse du geste = vitesse d’archet, hauteur = point de contact (haut = chevalet), pression de l’Apple Pencil = force ; main immobile = archet arrêté, reprise du geste = changement d’archet. *Hold* tient l’accord en cours (revoisé à chaque changement).
- **Clear** (sous les pistes) : *Track* vide la séquence de la piste choisie (motif euclidien sans impulsion : tournez *Pulses* pour remettre des notes), *All* toutes les pistes ; le son et l’harmonie restent. Rappuyer dans les 5 s annule.
- **Entrée audio** (plugin) : le bus d’entrée optionnel (side-chain, mono ou stéréo) excite les cordes de *Friction* avec l’excitateur *Entrée* (`Instrument::setExternalInput`).
- **Harmonie** : chaque voix reçoit l’accord et la gamme en cours, en hauteurs accordées (`Instrument::setHarmonyPitches`), par exemple pour accorder des cordes sympathiques.

### Accordages microtonaux

Paramètre **Accordage** (page SEQ, banque *TUNING*) : 12-TET, Pythagoricien, Mésotonique 1/4, Werckmeister III, Vallotti, Kirnberger III, Juste 5 et 7-limite, maqam Rast, Bayati, Hijaz, Saba, Sikah, makam Hicaz et Uşşak (53 commas), dastgah Shur et Segah, ragas Yaman, Bhairav, Bhairavi, 22 shrutis, série harmonique, slendro et pelog (mesures de gamelans), Thaï 7-EDO, 19/22/24/31/53-EDO, Bohlen–Pierce, Carlos Alpha et Beta, ou une gamme **Scala** (.scl + .kbm) importée par fichier ou glisser-déposer (gardée dans l’état du plugin et dans le navigateur). Réglages : *Dosage* (fondu 12-TET → accordage), *Ancrage* (tonique ou Do pour les tempéraments), *Diapason* (La 400–480 Hz), *MTS-ESP* (le plugin suit un maître ou en devient un).

Les séquenceurs pensent en **touches** ; l’accordage les change en hauteurs. Les accordages à 12 cases gardent toute l’harmonie d’origine (bit pour bit en 12-TET) et ne changent que la justesse ; les autres (5, 7, 13, 22, 31, 53 pas…, périodes autres que l’octave) font travailler progressions, accords et quatre algorithmes sur les degrés d’un mode de l’accordage. Détails, sources et limites : `docs/TUNING.md`.

### Séquenceur MIDI

Chaque piste a une **Destination** (voix interne, MIDI, les deux — en « MIDI » la voix n’est plus calculée), un **canal**, une transposition et une tessiture (page MIX). Les hauteurs microtonales passent en **MPE** (un canal par note, pitch bend ±48), en **MIDI Tuning Standard** (accord temps réel de chaque touche par SysEx) ou en touches brutes pour un synthé accordé pareil (ou client MTS-ESP). **Horloge MIDI** (24 par noire, start / continue / stop, position) qui suit l’hôte. Plugin : bus de sortie MIDI (application autonome : *Options*, sortie MIDI) ; navigateur : **Web MIDI** (choix de la sortie, envoi horodaté aligné sur le son). Aucune note bloquée aux changements de canal, de destination ou à l’arrêt. Détails : `docs/MIDI.md`.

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
- **Linux** : installez les dépendances JUCE (`libasound2-dev libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev libwebkit2gtk-4.1-dev libgtk-3-dev`).

Sans JUCE, le cœur seul et les outils se compilent avec `-DPENOMBRE_BUILD_PLUGIN=OFF`.

### Version navigateur

```bash
source /chemin/vers/emsdk/emsdk_env.sh
./web/build.sh
```

Le dossier `web/dist/` (index.html, app.js, worklet.js, style.css, penombre.wasm, assets/) se sert tel quel depuis n’importe quel serveur statique, par exemple `python3 -m http.server -d web/dist`. Il faut un navigateur récent avec AudioWorklet et WebAssembly SIMD (Chrome, Edge, Firefox, Safari 16.4+ / iOS 16.4+).

Raccourcis : clavier A W S E D F T G Y H U J K, Z/X pour l’octave, Espace pour la lecture. Le MIDI externe (et le MPE) est pris en charge via Web MIDI quand le navigateur l’autorise.

Le plugin embarque `web/index.html`, `app.js`, `style.css` et `web/assets/` à la compilation (option CMake `PENOMBRE_WEB_UI`, activée par défaut). Linux : `libwebkit2gtk-4.1-dev libgtk-3-dev` ; Windows : paquet NuGet WebView2 (ou `-DPENOMBRE_WEB_UI=OFF` pour l’interface native) ; macOS : rien de plus. Sans moteur web disponible à l’exécution, le plugin revient à l’interface native.

### Rendu hors-ligne

```bash
./build/tools/penombre_render demo.wav 60                     # scène par défaut, 60 s
./build/tools/penombre_render demo.wav 30 g.style=1 g.changes=8 t1.mix.engine=2
./build/tools/penombre_render --list                          # tous les identifiants
./build/tools/penombre_render rast.wav 30 g.tuning=8          # la scène par défaut en maqam Rast
./build/tools/penombre_test_tuning                            # tests accordages, Scala, harmonie, MIDI
```

---

## Notes et licences

- **Partitions** : aucune partition protégée n’a été copiée ni reproduite. Les algorithmes « Glass » et « Frahm » encodent des **procédés stylistiques généraux** (processus additifs, arpèges en boucle, ostinatos oscillants, pédales, houle dynamique, rubato…), et les progressions sont des tournures harmoniques génériques.
- **Chœur** : le modèle de voix du « MIFM1 » n’était pas disponible ici. Le moteur *Chœur* est donc un nouveau modèle formantique écrit pour Pénombre.
- **Marques** : Torso, Reason Studios (Friktion, Objekt), Roland (Juno‑60), Moog (Taurus, Sirin) et Mutable Instruments sont des marques de leurs propriétaires. Pénombre s’en inspire musicalement, sans affiliation, et n’en reprend aucun code ni échantillon propriétaire.
- **JUCE** est sous double licence AGPLv3 / commerciale. Distribuer le plugin en sources fermées nécessite une licence JUCE.
- **Clouds** (Mutable Instruments, Émilie Gillet) est sous licence MIT. La notice d’origine est conservée dans `third_party/clouds/`.
- **MTS-ESP** (ODDSound) : bibliothèques client et maître sous licence 0BSD, copiées sans modification dans `third_party/mts-esp/` (plugin seulement ; `libMTS` est chargée à l’exécution si elle est installée).
- **Accordages** : valeurs calculées depuis leur définition ou reprises de publications citées dans `docs/TUNING.md` (Barbour, Werckmeister, Farhat, Arel–Ezgi–Uzdilek, Surjodiningrat et al. via Sethares, Morton, Carlos, Bohlen–Pierce) ; aucun fichier de l’archive Scala n’est copié.
- **Polices** : JetBrains Mono et Space Grotesk, SIL Open Font License (`web/assets/fonts/`).
- **Images de l’interface** (encodeur, pad, texture d’aluminium) : rendues avec gpt-image-2 (OpenAI) puis détourées.
- **Friction** est écrit à partir des articles publiés (Russo, Ducceschi, Bilbao ; Woodhouse) ; aucun code GPL ni sans licence n’y est repris.
- Code de Pénombre : à vous de choisir la licence (compatible AGPLv3 si vous distribuez avec JUCE sous AGPL).
