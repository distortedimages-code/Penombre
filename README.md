# Pénombre

Synthétiseur / séquenceur algorithmique : un séquenceur génératif à six pistes (Euclide façon Torso T1, processus « Glass », jeu « Frahm », basse suiveuse), huit moteurs en **modélisation physique** (pianos, cordes, vents, voix, percussions accordées, cloches et gongs, claviers électriques, synthèse analogique) où chaque note est très légèrement différente, 128 presets avec leur chorus, leur couleur et leur réverbération intégrés, un écho à bande interactif, la réverbération Clouds, **Espace** (réverbération à convolution sur douze lieux réels mesurés), **Corps** (caisses d’instruments mesurées, en insert sur chaque piste) et quatre LFO assignables façon Torso S4. Il joue dans 34 **accordages microtonaux** (tempéraments historiques, intonation juste, maqamat, makamlar, dastgah, ragas, gamelan, EDO, Bohlen–Pierce…) ou toute gamme **Scala** importée, et sert aussi de **séquenceur MIDI à six pistes** (MPE, MIDI Tuning Standard, horloge, MTS-ESP).

Le même cœur C++17 (aucune dépendance) est compilé :

- en **plugin JUCE** : Standalone (APP), VST3, AU (macOS), LV2 (Linux) ;
- en **WebAssembly** (SIMD) pour la **version navigateur** (AudioWorklet).

L’**interface « Instrument »** (HTML/CSS/JS, en anglais) est la même partout : le navigateur l’affiche directement, le plugin l’embarque dans une WebView JUCE (`juce::WebBrowserComponent`). Une façade minimale (6 pads de pistes, 8 commandes, 16 pas, 7 pages, 4 LFO) et un écran OLED qui porte toute l’information.

- **Deux moitiés, deux couleurs.** *SEQUENCER*, en orange, décide quelles notes sont jouées : **HARMONY** (les accords des six pistes), **PATTERN** (le motif de la piste), **MIDI OUT**. *SOUND*, en bleu, décide comment elles sonnent : **VOICE** (l’instrument de la piste), **MIX**, **FX**. *MODULATION* prend la couleur du LFO choisi. Toute la façade prend la couleur de la page affichée.
- **Trois commandes.** Un potard pour une quantité, une fenêtre de sélection pour un choix (un clic sur une ligne la choisit ; un clic sur la ligne allumée ouvre la liste entière), un interrupteur pour marche / arrêt.
- **Des schémas vivants.** Sous chaque commande, un petit dessin montre ce que fait le réglage à sa valeur actuelle ; il s’allume et s’anime pendant le geste (`web/assets/glyphs.js`). L’écran donne le nom du réglage, une phrase, et l’effet : sur PATTERN, les notes que la piste **va** jouer, calculées par le vrai séquenceur, glissent vers leur nouvelle place, avec le contour de l’état d’avant.

Elle s’adapte à l’écran : façade complète (ordinateur, iPad à l’horizontale), tablette à la verticale, téléphone en une colonne. Protocole interface ↔ moteur : `docs/UI_BRIDGE.md`.

---

## Architecture

```
core/src/
  dsp/          Dsp.h (filtres, enveloppes, lignes à retard…), Oversampler.h (FIR demi-bande Kaiser, 2×/4×),
                Fft.* (FFT réelle Stockham, radix 4, tableaux séparés re/im)
  seq/          Harmony.*  — gammes, progressions (Glass, Pärt, Frahm, Reznor/Ross, Libre), mutations, en touches
                Sequencer.* — 4 algorithmes par piste, horloge à l’échantillon près
  tuning/       Tuning.*   — bibliothèque d’accordages, lecteurs Scala .scl/.kbm, touche → hauteur
  midi/         MidiOut.*  — sortie MIDI des pistes : canaux, MPE, MTS SysEx, horloge
  engines/      Instrument.h, Macros.*, EngineRegistry.cpp + un dossier par moteur (piano, strings, winds, voices,
                lames, resonators, electric, analog), chacun documenté dans docs/<moteur>/README.md
  organic/      Organic.*  — variation de chaque note, individualité de l’instrument, dérive, mémoire du jeu
  fx/voice/     effets de voix par piste : couleur, chorus, réverbération algorithmique (docs/VOICE_FX.md)
  fx/           TapeEcho, CloudsReverb (adaptée de Mutable Instruments), MasterBus,
                Convolver (convolution partitionnée non uniforme), ImpulseBank / ImpulseShaper (réponses
                impulsionnelles), Espace (lieu) et Corps (caisse d’instrument), ImpulseLibrary.h (généré)
  mod/          Modulation.h — 4 LFO, 12 destinations chacun
  Params.h      registre unique des paramètres (moteur, APVTS JUCE, JSON web)
  Engine.*      graphe complet : séquenceur → voix suréchantillonnées → mixage → effets → bus master
  Scenes.*      scènes d’usine
  UiJson.*      descriptions JSON partagées (paramètres, accords) pour l’interface
plugin/         processeur JUCE (MTS-ESP client / maître), WebEditor (interface web embarquée), ancienne interface native en secours
web/            interface (index.html, app.js, style.css, assets/), AudioWorklet, API C exportée (src/)
tools/          penombre_render (rendu hors-ligne en WAV), penombre_audition (tous les presets d’un moteur),
                les programmes de test,
                ir/prepare.py (téléchargement et préparation reproductibles des réponses impulsionnelles)
assets/ir/      réponses impulsionnelles (FLAC 16 bits, 48 kHz) et LICENCES.md
tests/          tests de chaque moteur (engines/), séquenceur, presets, couche organique, effets de voix, test_tuning (accordages, Scala, harmonie, MIDI)
third_party/    clouds (MIT), mts-esp (0BSD), dr_libs (domaine public / MIT-0)
```

Toutes les valeurs passent par un registre unique (`ParamLayout`). Les identifiants sont préfixés : `g.` (global), `t1.` à `t6.` (séquence), `t1.mix.` (mixage, envois, corps), `t1.<moteur>.` (voix), `fx.echo.`, `fx.rev.`, `fx.space.`, `fx.master.`, `lfo1.` à `lfo4.`. Le plugin JUCE, la version web et l’outil de rendu exposent donc exactement les mêmes réglages.

### Séquenceur

Chaque piste choisit un **algorithme** (page *PATTERN*, commande *Pattern* ; à l’écran : *Euclid*, *Process*, *Ostinato*, *Bass*). Les noms de compositeurs ne servent qu’aux **progressions d’accords** (page *HARMONY*) :

| Algorithme | Idée |
|---|---|
| **Euclid** (façon Torso T1) | Pas / impulsions / rotation, répétitions avec rythme « balle qui rebondit » (temps, allure), voicing et styles d’arpège, hauteur / harmonie / phrase / mélodie, accents. |
| **Process** (répétitif, façon Glass) | Figures arpégées sur l’accord courant et *processus additif / soustractif* : la figure grandit ou rétrécit note par note, se répète N fois par étape, avec voix croisées (3:2, 4:3, octave) et conduite des voix entre accords. |
| **Ostinato** (façon Frahm) | Ostinato qui oscille entre deux notes de l’accord (intervalle de tierce à quinte), basse pédale, mélodie motivique dans un registre restreint, « houle » de vélocité, rubato, respirations et densité. |
| **Bass** | Lit les notes jouées par une autre piste et en dérive une basse (fondamentale, quinte, octaves, marche, pédale, contrepoint…) avec son propre rythme et du portamento. |

**Harmonie** : tonique et gamme (10 modes), accordage (voir plus bas), style de progression, **nombre de changements de 1 à 8**, mesures par accord, variation et mutation (les cycles suivants se transforment peu à peu : relatif, sus, add9, renversements, emprunts). Le mode « accord au clavier » laisse un accord tenu au clavier remplacer la progression.

**Extraction de basse** : page *MIX*, choisissez la piste à suivre, puis touchez l’un des pads *BASS → n* : la piste *n* jouera la basse. La destination passe en algorithme *Basse* avec un son de basse, à l’octave 2.

### Moteurs de voix

Chaque moteur a **deux couches** (page *VOICE*) : la première montre ses 8 commandes principales, dont des **macros** qui déplacent plusieurs réglages à la fois (par exemple *Pressure* des Strings : force et vitesse d’archet) ; *DETAIL ›* ouvre toutes les sections. Les macros sont neutres à 0 et s'ajoutent aux réglages de détail, comme un LFO tenu. Le nom du moteur, en haut de l'écran, ouvre le menu des moteurs. Les pads du bas servent à essayer le son : *Hold* (l'accord en cours sonne), octave, notes de la gamme. Avec les *Strings* à l’archet, l’écran montre la corde : la frotter du doigt joue l'archet.

| Moteur | Instruments | Principe |
|---|---|---|
| **Piano** | grand de concert, demi-queue, droit, droit à feutre, vieux droit, piano préparé | marteau feutré non linéaire, cordes raides couplées au chevalet (double déclin), table d’harmonie, pédale et résonances sympathiques, bruits de mécanique |
| **Strings** | violon, alto, violoncelle, contrebasse, viole, harpe, guitares ; de 1 à 16 musiciens | archet et corde en guides d’onde, colophane, corps, main gauche et oreille du musicien ; cordes sympathiques ; archet à la main |
| **Winds** | flûtes, clarinettes, hautbois, cor anglais, basson, ocarina, shakuhachi, harmonium, accordéon, orgue | jet d’air ou anche couplés à la perce ; souffle, langue, embouchure |
| **Voices** | solistes et chœurs de 2 à 16 chanteurs | source glottique et conduit vocal de 38 à 56 sections, conduit nasal ; bouche fermée, chant diphonique |
| **Mallets** (`lames`) | marimba, vibraphone, célesta, glockenspiel, piano jouet, boîte à musique, kalimba, handpan, tambour à langues, gendèr, crotales, verres | modes calculés (poutres de Timoshenko) ou mesurés, maillets par contact non linéaire, tubes, étouffoirs ; **mélanges** de deux instruments |
| **Resonators** | cloches, bols chantants, gongs, tam-tam, timbales, bois, pierres, harmonica de verre | synthèse modale, frappe et frottement, plaques non linéaires quand on frappe fort |
| **Electric** | pianos à lames et à anches, orgue à roues phoniques, Ondes | lame et capteur, anche électrostatique, roues et cabine tournante, ruban et haut-parleurs résonants |
| **Analog** | deux polyphoniques, basse, machine à cordes | circuits modélisés composant par composant ; chaque voix est une carte un peu différente |

Chaque moteur a 16 **presets** (choisis en haut de l’écran), effets de voix compris. **Life** règle l’écart entre deux notes (0 % = machine, 50 % = musicien attentif) et **Wear** l’âge de l’instrument.

Chaque moteur choisit son facteur de suréchantillonnage (1×, 2× ou 4×) selon le réglage global *Qualité*. La décimation utilise des FIR demi-bande Kaiser (> 110 dB de réjection, réponse plate à 0,00 dB jusqu’à 21 kHz).

### Effets

- **Effets de voix** (par piste, enregistrés dans les presets, `docs/VOICE_FX.md`) : couleur (bande, poussière, cabine tournante, trémolo, halo, montée), chorus (cinq modes) et **réverbération algorithmique** intégrée au son.
- **Écho à bande** : vitesse de bande avec inertie du cabestan (ralentir, accélérer, arrêter), têtes multiples, réinjection saturante, **boucle** (la bande tourne sans nouvelle écriture), pleurage / scintillement, souffle et usure.
- **Réverbération Clouds** : la réverbération de Mutable Instruments Clouds (MIT, Émilie Gillet), adaptée en flottant avec modulation et prédélai.
- **Espace** (envoi, à côté de la réverbe Clouds) : réverbération à convolution sur des lieux réels mesurés — sauna, cage d’escalier, salle de classe, salon de musique (Brahmssaal de Detmold), grotte, tunnel, salle de concert, chapelle, hall de réacteur, cathédrale (York Minster), mausolée (Hamilton), ressort. Pré-délai, *Taille* (rééchantillonnage de la réponse : loi des maquettes, délais × s, modes ÷ s), *Déclin* et *Amortissement* (enveloppes de décroissance par bande, calées sur le T30 mesuré de chaque bande), coupe-bas, coupe-haut, largeur, *Proximité* (balance réflexions précoces / queue), *Air* (le souffle propre du lieu : bruit rose très faible qui respire, passé dans la salle) et *Sympathie* (cordes sympathiques accordées sur l’accord en cours, comme un piano pédale enfoncée). Envoi par piste, retour et « Écho→Espace » dans les retours.
- **Corps** (insert par piste, latence nulle) : la caisse d’un instrument réel — guitares Torres (1859), Torres en papier mâché (1862), romantique (Pagés, 1806), flamenca (Conde, 1964), ukulélé, rabâb — avec dosage et taille (instrument plus petit ou plus grand).
- **Convolution** : partitions non uniformes (B = 128 à 48 kHz puis ×8 par niveau), travail des grandes partitions réparti sur les blocs, noyaux reconstruits par petites tranches puis enchaînés en fondu, aucune allocation sur le fil audio. Une salle de 4 s en stéréo coûte environ 0,7 % d’un cœur.
- **Bus master** : correction douce, saturation légère et limiteur.

### Modulation (façon Torso S4)

Quatre LFO (sinus, triangle, rampes, carré, aléatoire, lissé, dérive), libres ou synchronisés au tempo. Pour assigner : touchez un pad LFO (il clignote), puis tournez n’importe quelle commande, sur n’importe quelle page. Le geste règle la profondeur, bipolaire ; un double‑clic retire l’assignation ; re-toucher le pad ou Échap désarme. Chaque LFO accepte 12 destinations. Les arcs de couleur autour des potards montrent la plage modulée, et la LED blanche la valeur instantanée.

### Expression

- **MPE** (plugin et Web MIDI) : pression, glissé (CC74) et pitch bend par note, aftertouch polyphonique, transmis aux voix (`Instrument::noteExpression`).
- **Archet tactile** (moteur *Strings*, page *VOICE*) : frottez la corde affichée — vitesse du geste = vitesse d’archet, hauteur = point de contact (haut = chevalet), pression de l’Apple Pencil = force ; main immobile = archet arrêté, reprise du geste = changement d’archet. *Hold* tient l’accord en cours (revoisé à chaque changement).
- **Clear** (sous les pistes) : *Track* vide la séquence de la piste choisie (motif euclidien sans impulsion : tournez *Pulses* pour remettre des notes), *All* toutes les pistes ; le son et l’harmonie restent. Rappuyer dans les 5 s annule.
- **Harmonie** : chaque voix reçoit l’accord et la gamme en cours, en hauteurs accordées (`Instrument::setHarmonyPitches`), par exemple pour accorder des cordes sympathiques.

### Accordages microtonaux

Paramètre **Accordage** (page *HARMONY*, banque *TUNING* ; le chemin en haut de l’écran, *TUNING ▸ LOAD SCALA ▾*, ouvre le menu d’import) : 12-TET, Pythagoricien, Mésotonique 1/4, Werckmeister III, Vallotti, Kirnberger III, Juste 5 et 7-limite, maqam Rast, Bayati, Hijaz, Saba, Sikah, makam Hicaz et Uşşak (53 commas), dastgah Shur et Segah, ragas Yaman, Bhairav, Bhairavi, 22 shrutis, série harmonique, slendro et pelog (mesures de gamelans), Thaï 7-EDO, 19/22/24/31/53-EDO, Bohlen–Pierce, Carlos Alpha et Beta, ou une gamme **Scala** (.scl + .kbm) importée par fichier ou glisser-déposer (gardée dans l’état du plugin et dans le navigateur). Réglages : *Dosage* (fondu 12-TET → accordage), *Ancrage* (tonique ou Do pour les tempéraments), *Diapason* (La 400–480 Hz), *MTS-ESP* (le plugin suit un maître ou en devient un).

Les séquenceurs pensent en **touches** ; l’accordage les change en hauteurs. Les accordages à 12 cases gardent toute l’harmonie d’origine (bit pour bit en 12-TET) et ne changent que la justesse ; les autres (5, 7, 13, 22, 31, 53 pas…, périodes autres que l’octave) font travailler progressions, accords et quatre algorithmes sur les degrés d’un mode de l’accordage. Détails, sources et limites : `docs/TUNING.md`.

### Séquenceur MIDI

Chaque piste a une **Destination** (voix interne, MIDI, les deux — en « MIDI » la voix n’est plus calculée), un **canal**, une transposition et une tessiture (page **MIDI OUT** : un tableau des six pistes, un pad par piste pour passer de *INT* à *MIDI* puis *BOTH*, *CLOCK*, *OUTPUT* pour choisir la sortie, *PANIC*). Les hauteurs microtonales passent en **MPE** (un canal par note, pitch bend ±48), en **MIDI Tuning Standard** (accord temps réel de chaque touche par SysEx) ou en touches brutes pour un synthé accordé pareil (ou client MTS-ESP). **Horloge MIDI** (24 par noire, start / continue / stop, position) qui suit l’hôte. Plugin : bus de sortie MIDI (application autonome : *Options*, sortie MIDI) ; navigateur : **Web MIDI** (choix de la sortie, envoi horodaté aligné sur le son). Aucune note bloquée aux changements de canal, de destination ou à l’arrêt. Détails : `docs/MIDI.md`.

---

## Distribution macOS et mises à jour

- **Site** : `site/` (page de présentation et de téléchargement), publié sur GitHub Pages par
  `.github/workflows/site.yml` avec la version navigateur dans `app/` et quelques démos (`site/audio.txt`).
  Réglage du dépôt nécessaire une fois : *Settings › Pages › Source : GitHub Actions*.
- **DMG** : `.github/workflows/macos.yml` compile sur macOS (binaire universel Apple Silicon + Intel,
  macOS 11+) l’application, l’Audio Unit et le VST3, puis `tools/macos/package.sh` fait un installateur
  (`Install Penombre.pkg`) dans `Penombre-macOS.dmg`, avec son empreinte SHA-256. Chaque push sur `main`
  produit le DMG comme artefact du workflow ; un tag `vX.Y.Z` le publie en *release* GitHub.
- **Version** : écrite une seule fois, dans `core/src/Version.h` (le tag doit correspondre). Les notes de
  version viennent de `CHANGELOG.md`.
- **Publier une version** : changer `core/src/Version.h`, ajouter la section dans `CHANGELOG.md`, pousser,
  puis sur GitHub : *Actions › macOS › Run workflow*, cocher *Publier* (ou pousser un tag `v0.4.0`).
- **Mises à jour dans l’instrument** (`plugin/src/Updater.*`) : un clic sur PÉNOMBRE (en haut à gauche) ouvre
  le menu À propos. L’application et les plug-ins demandent à l’API GitHub la dernière version (au plus une
  fois par jour, désactivable ; aucune donnée envoyée hors de la requête), téléchargent le DMG dans
  `~/Downloads`, vérifient son SHA-256, le montent et ouvrent l’installateur.
- **Signature** : sans certificats, les binaires sont signés ad hoc (macOS demande un clic droit › Ouvrir à
  la première installation). Avec un compte Apple Developer, ajouter les secrets décrits en tête de
  `macos.yml` : signature Developer ID et notarisation se font alors automatiquement.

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

Sans JUCE, le cœur seul et les outils se compilent avec `-DPENOMBRE_BUILD_PLUGIN=OFF`. Tests de la convolution (exactitude, latence, fondus, silence, dénormaux, Espace, Corps, coût CPU) : `./build/tools/penombre_test_convolver` (`--quick` sous valgrind). Chaque moteur a le sien : `./build/tools/penombre_test_piano` (`strings`, `winds`, `voices`, `lames`, `resonators`, `electric`, `analog`), avec `only <test>` pour n’en lancer qu’une partie ; les tests communs sont `penombre_test_{sequencer,presets,macros,organic,voicefx,tuning}`. Dans le navigateur, `node web/bench.mjs` mesure le coût des scènes et `node web/bench_tails.mjs <moteur 0..7>` celui des notes qui s’éteignent.

Les réponses impulsionnelles de `assets/ir/` sont produites par `python3 tools/ir/prepare.py` (numpy, scipy, curl, ffmpeg) : le script retélécharge les sources, vérifie leur SHA-256 et régénère les FLAC, `assets/ir/LICENCES.md` et `core/src/fx/ImpulseLibrary.h`.

### Version navigateur

```bash
source /chemin/vers/emsdk/emsdk_env.sh
./web/build.sh
```

Le dossier `web/dist/` (index.html, app.js, worklet.js, style.css, penombre.wasm, assets/, ir/ — les réponses impulsionnelles, 1,7 Mo) se sert tel quel depuis n’importe quel serveur statique, par exemple `python3 -m http.server -d web/dist`. Il faut un navigateur récent avec AudioWorklet et WebAssembly SIMD (Chrome, Edge, Firefox, Safari 16.4+ / iOS 16.4+).

Raccourcis : clavier A W S E D F T G Y H U J K, Z/X pour l’octave, Espace pour la lecture. Le MIDI externe (et le MPE) est pris en charge via Web MIDI quand le navigateur l’autorise.

Le plugin embarque `web/index.html`, `app.js`, `style.css` et `web/assets/` à la compilation (option CMake `PENOMBRE_WEB_UI`, activée par défaut). Linux : `libwebkit2gtk-4.1-dev libgtk-3-dev` ; Windows : paquet NuGet WebView2 (ou `-DPENOMBRE_WEB_UI=OFF` pour l’interface native) ; macOS : rien de plus. Sans moteur web disponible à l’exécution, le plugin revient à l’interface native.

### Rendu hors-ligne

```bash
./build/tools/penombre_render demo.wav 60                     # scène par défaut, 60 s
./build/tools/penombre_render demo.wav 30 g.style=1 g.changes=8 t1.mix.engine=2
./build/tools/penombre_render demo.wav 30 fx.space.ir=9 t1.mix.body=1   # cathédrale, guitare Torres sur T1
./build/tools/penombre_render flute.wav 20 preset=1:winds:0      # premier preset de Winds sur la piste 1
./build/tools/penombre_audition winds sortie/ mp3             # tous les presets d’un moteur
./build/tools/penombre_render --list                          # tous les identifiants
./build/tools/penombre_render rast.wav 30 g.tuning=8          # la scène par défaut en maqam Rast
./build/tools/penombre_test_tuning                            # tests accordages, Scala, harmonie, MIDI
```

---

## Notes et licences

- **Partitions** : aucune partition protégée n’a été copiée ni reproduite. Les algorithmes « Glass » et « Frahm » encodent des **procédés stylistiques généraux** (processus additifs, arpèges en boucle, ostinatos oscillants, pédales, houle dynamique, rubato…), et les progressions sont des tournures harmoniques génériques.
- **Marques** : Torso, et Mutable Instruments sont des marques de leurs propriétaires. Pénombre s’en inspire musicalement, sans affiliation, et n’en reprend aucun code ni échantillon propriétaire.
- **JUCE** est sous double licence AGPLv3 / commerciale. Distribuer le plugin en sources fermées nécessite une licence JUCE.
- **Clouds** (Mutable Instruments, Émilie Gillet) est sous licence MIT. La notice d’origine est conservée dans `third_party/clouds/`.
- **MTS-ESP** (ODDSound) : bibliothèques client et maître sous licence 0BSD, copiées sans modification dans `third_party/mts-esp/` (plugin seulement ; `libMTS` est chargée à l’exécution si elle est installée).
- **Accordages** : valeurs calculées depuis leur définition ou reprises de publications citées dans `docs/TUNING.md` (Barbour, Werckmeister, Farhat, Arel–Ezgi–Uzdilek, Surjodiningrat et al. via Sethares, Morton, Carlos, Bohlen–Pierce) ; aucun fichier de l’archive Scala n’est copié.
- **Réponses impulsionnelles** (`assets/ir/`, détail et attribution de chaque fichier dans `assets/ir/LICENCES.md`, préparées par `tools/ir/prepare.py`) :
  - *OpenAIR* — Open Acoustic Impulse Response Library, Audiolab, University of York, www.openairlib.net, **CC BY 4.0** : Creswell Crags (Francis Stevens, Joe Rees-Jones), Innocent Railway Tunnel, Jack Lyons Concert Hall, R1 Nuclear Reactor Hall (Dr. Damian T. Murphy), York Minster, Hamilton Mausoleum (Dr. Damian T. Murphy), Slinky IR.
  - *Aachen Impulse Response Database* (IKS, RWTH Aachen University ; M. Jeub, M. Schäfer, H. Krüger, C. M. Nelke, C. Beaugeant, P. Vary), **licence MIT** (© 2011 RWTH Aachen University) : escalier, salle de cours, Aula Carolina.
  - *Dataset of sauna impulse responses* (K. Prawda, A. Pitkänen, S. J. Schlecht, Aalto University), doi:10.5281/zenodo.14851522, **CC BY 4.0**.
  - *Open Database of Spatial Room Impulse Responses at Detmold University of Music* (S. V. Amengual Garí, B. Sahin, D. Eddy, M. Kob), doi:10.5281/zenodo.4116247, **CC BY 4.0** : Brahmssaal.
  - *Archive for the acoustical documentation of classical Spanish guitars…* (Robert Mores, HAW Hamburg), doi:10.5281/zenodo.4604577, **CC BY 4.0** : guitares Torres 1859 et 1862, Pagés 1806, Conde 1964.
  - *Vibroacoustic reproducibility of 3D-printed PLA+ and wood soundboards for ukuleles — data* (S. Labraña, A. Gajardo, V. Correa, C. Espinoza), doi:10.5281/zenodo.24480321, **CC BY 4.0** : ukulélé.
  - *Bridge admittance measurements of a Moroccan rabāb* (T. Hirsch, A. Mayer), doi:10.5281/zenodo.10079910, **CC BY 4.0**.
  - Les fichiers sont des œuvres dérivées (découpe, rééchantillonnage, décodage B-format, fondus, normalisation) ; les auteurs n’approuvent pas Pénombre.
- **dr_flac** (David Reid, domaine public / MIT-0) lit les FLAC dans les outils hors-ligne (`third_party/dr_libs/`).
- **Polices** : JetBrains Mono et Space Grotesk, SIL Open Font License (`web/assets/fonts/`).
- **Images de l’interface** (encodeur, pad, texture d’aluminium) : rendues avec gpt-image-2 (OpenAI) puis détourées.
- **Les huit moteurs** sont écrits à partir des articles et ouvrages cités dans `docs/<moteur>/README.md` ; aucun code GPL ni sans licence n’y est repris. Chaque page dit aussi ce qui est mesuré, ce qui est estimé et les limites du modèle.
- Code de Pénombre : à vous de choisir la licence (compatible AGPLv3 si vous distribuez avec JUCE sous AGPL).
