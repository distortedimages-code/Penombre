# Accordages microtonaux

Pénombre joue dans 34 accordages intégrés (tempéraments historiques, intonation juste, maqamat, makamlar,
dastgah, ragas, gamelan, EDO, échelles sans octave) et dans toute gamme Scala importée. Les progressions, les
quatre algorithmes du séquenceur, les cordes sympathiques de *Friction* et la sortie MIDI suivent l'accordage.

Code : `core/src/tuning/Tuning.*` (bibliothèque, lecteurs Scala, correspondance touche → hauteur),
`core/src/seq/Harmony.*` (harmonie en touches), `core/src/seq/Sequencer.cpp`, `core/src/Engine.cpp`.
Tests : `tests/test_tuning.cpp` (`penombre_test_tuning`).

---

## 1. Le modèle : des touches, puis des hauteurs

Les séquenceurs et le moteur harmonique ne produisent plus des notes MIDI mais des **touches** (des entiers).
Juste avant les voix et la sortie MIDI, le moteur convertit chaque touche en **hauteur** (numéro de note MIDI
fractionnaire, donc microtonal) avec la table de l'accordage actif (`TuningMap::pitch`). Une note relâchée
reprend toujours la hauteur de son attaque, même si l'accordage a changé entre-temps (pas de note bloquée).

Il y a deux familles d'accordages.

### 1.1 Accordages chromatiques (12 cases par octave)

Tempéraments, intonation juste à 12 notes, et les gammes à 7 notes des traditions modales placées sur 12
cases (maqam, makam, dastgah, raga).

- Une touche **est** une note MIDI, l'octave compte 12 touches : toute l'harmonie d'origine (10 modes, chiffrages
  romains, mutations, accord au clavier) fonctionne sans changement, **bit pour bit** en 12-TET (vérifié par des
  rendus identiques à l'octet près avant/après).
- Seule la hauteur de sortie change : la case `k` au-dessus de l'ancrage sonne à `cents[k]` au lieu de `100 k`.
- **Ancrage** (`g.anchor`) : *Auto* ancre les tempéraments historiques sur **Do** (chaque tonalité garde sa couleur,
  c'est leur raison d'être : en Werckmeister III, *Mi majeur* n'a pas la même tierce que *Do majeur*) et tout le reste
  sur la **tonique**. On peut forcer l'un ou l'autre.
- Les gammes **à mode imposé** (maqam Rast, Bayati…, makam Hicaz, Uşşak, dastgah Shur, Segah, ragas) placent leurs
  7 degrés sur 7 cases (Mi½♭ sur la case Mi, etc.) ; le mode remplace la *Gamme* globale et choisit la famille
  majeure ou mineure des progressions (mineure si la case de tierce mineure est dans le mode). Les cases hors du
  mode (accords chromatiques, clavier) gardent le 12-TET (maqam, makam, dastgah) ou l'intonation juste à 5 limites
  (ragas).

### 1.2 Accordages à degrés (N pas par période)

EDO (19, 22, 24, 31, 53), Thaï 7-EDO, 22 shrutis, série harmonique, gamelan, Bohlen–Pierce, Carlos Alpha et Beta,
et toute gamme importée qui n'a pas exactement 12 pas par octave.

- **Une touche par pas** (correspondance linéaire de Scala) : la touche `60 + tonique` est la tonique du 4ᵉ registre,
  la touche suivante le pas suivant, `P` touches plus haut la même note une **période** plus haut (octave, ou tritave
  3/1 pour Bohlen–Pierce, octave étirée du slendro, 1170 c pour Alpha…).
- **Registre** : le paramètre *Octave* des pistes choisit la période la plus proche du registre 12-TET correspondant
  (`round((octave − 4) × 1200 / période)`).
- **Mode** : la musique utilise un sous-ensemble des pas (§ 2). Les mélodies, arpèges, figures Glass, ostinatos Frahm,
  marches de basse parcourent les degrés de ce mode.
- **Accords** : empilements de degrés du mode. L'*empilement* `s` (degrés entre deux notes de l'accord) est 2 pour les
  modes de 4 à 7 degrés (tierces diatoniques ; *kempyung* d'environ 480 c pour le slendro), sinon la valeur qui donne
  des intervalles moyens les plus proches d'une tierce (350 c).
- **Progressions** : les mêmes gabarits de styles (Glass, Pärt, Frahm, Reznor/Ross, Libre) lus **en degrés** :
  le chiffre romain donne le degré du mode (directement dans un mode heptatonique ; ailleurs, le degré le plus
  proche de la hauteur 12-TET du chiffrage), la tierce devient `s` degrés, la quinte `2 s`, la septième `3 s`,
  la neuvième une période + une seconde, *sus2/sus4* `s ∓ 1`. La qualité (majeur, mineur, neutre, diminué…) vient
  donc du mode et de l'accordage, comme en harmonie diatonique. Les mutations (relatif, suspension, add9,
  renversement, septième) sont faites en degrés.
- **Garde-fou** pour les modes de 6 ou de plus de 7 degrés : une tierce hors de 230–470 c ou une quinte hors de
  620–790 c (620–1000 c sans octave) est remplacée par le degré voisin s'il tombe dedans.
- **Noms d'accords** : chiffre romain du degré du mode (minuscule si la tierce fait moins de 340 c), `°`, `+`, `sus`,
  `7`, `maj7`, `add9`, basse `/III`.

### 1.3 Ce que deviennent les algorithmes

| Algorithme | En touches |
|---|---|
| Euclide (T1) | degrés du mode (*Hauteur*, *Phrase*, *Mélodie*), empilements convertis en degrés, *Ambitus* en périodes, tintinnabuli = notes de l'accord au-dessus de la voix M dans la même période |
| Glass | notes de l'accord en touches avec conduite des voix (coût en touches), figures « gamme » repliées autour de l'accord (fenêtre de ~16 demi-tons convertie en touches), contre-voix une période plus bas |
| Frahm | basse pédale deux registres plus bas, balancement entre deux notes de l'accord distantes de **250 à 750 cents** (tierce à quinte, mesuré dans l'accordage), mélodie chantée repliée dans un registre d'au moins une période |
| Basse | fondamentale, pédale, quinte (`fifth` : la touche la plus proche de 3/2, ou de 5/3 pour une tritave), octave = période, marche avec note d'approche (±2 ou −1 demi-ton convertis en touches puis ramenés dans le mode), contrepoint |
| Bourdon (page BOW) | notes de l'accord dans le registre de la piste, ramenées par périodes dans 12–115 |

Tous les tests (`testSequencer`) vérifient, pour 11 accordages × 4 algorithmes × 2 jeux de réglages, que plus de
97 % des notes (100 % en pratique) tombent dans la gamme d'accord, que les hauteurs restent dans 12–112 et que
chaque piste joue.

---

## 2. Le mode d'un accordage à degrés

| Règle | Accordages | Mode |
|---|---|---|
| *Gamme* | EDO, 22 shrutis, Thaï, Carlos Alpha/Beta, grandes gammes importées | les degrés de la *Gamme* globale (Majeur, Dorien…), chacun posé sur le pas le plus proche de sa **cible juste** : 1/1, 16/15, 9/8, 6/5, 5/4, 4/3, 45/32, 3/2, 8/5, 5/3, 9/5, 15/8 |
| Tous les pas | slendro, série harmonique, gammes importées de 12 notes ou moins | tous les pas |
| Imposé | Pelog bem / barang, Bohlen–Pierce (mode Lambda) | celui de l'accordage |

Ainsi *31-EDO + Majeur* donne le majeur mésotonique (0 5 10 13 18 23 28), *53-EDO + Majeur* le majeur de Zarlino
(tierce 5/4 = 17 pas), *53-EDO + Mineur* la tierce 6/5 (14 pas), *22 shrutis + Majeur* les shrutis 9/8, 5/4, 4/3, 3/2,
5/3, 15/8. En 24-EDO, la *Gamme* retombe sur les demi-tons : les quarts de ton passent par les maqamat (§ 3).

---

## 3. Bibliothèque

| # | Nom | Famille | Pas / période | Mode | Source |
|---|---|---|---|---|---|
| 0 | 12-TET | égal | 12 / 1200 | Gamme | — |
| 1 | Pythagoricien | tempérament (Do) | 12 | Gamme | quintes pures 3/2 de Mi♭ à Sol♯ |
| 2 | Mésotonique 1/4 | tempérament (Do) | 12 | Gamme | Aron (1523) ; Barbour, *Tuning and Temperament* (1951) |
| 3 | Werckmeister III | tempérament (Do) | 12 | Gamme | Werckmeister, *Musicalische Temperatur* (1691) : Do-Sol-Ré-La et Si-Fa♯ réduites d'1/4 de comma pythagoricien |
| 4 | Vallotti | tempérament (Do) | 12 | Gamme | Vallotti (v. 1750) : Fa-Do-Sol-Ré-La-Mi-Si réduites d'1/6 de comma pythagoricien |
| 5 | Kirnberger III | tempérament (Do) | 12 | Gamme | Kirnberger (1779) : Do-Sol-Ré-La-Mi réduites d'1/4 de comma syntonique, schisma sur Fa♯-Do♯ |
| 6 | Juste 5-limite | juste (tonique) | 12 | Gamme | table asymétrique 1/1 16/15 9/8 6/5 5/4 4/3 45/32 3/2 8/5 5/3 9/5 15/8 |
| 7 | Juste 7-limite | juste (tonique) | 12 | Gamme | 1/1 15/14 9/8 7/6 5/4 4/3 7/5 3/2 14/9 5/3 7/4 15/8 (choix de Pénombre : mineur septimal 6:7:9 cohérent sur i, iv, v, ♭III, ♭VI) |
| 8–12 | Maqam Rast, Bayati, Hijaz, Saba, Sikah | maqam | 12 cases, 7 degrés | imposé | ajnas et notation 24-TET de maqamworld.com (S. Abu Shumays) ; Marcus, *Arab Music Theory in the Modern Period* (1989) |
| 13–14 | Makam Hicaz, Uşşak | makam | 12 cases, 7 degrés | imposé | système Arel–Ezgi–Uzdilek (53 commas de Holder) : Hicaz = 5 + 12 + 5 commas + pentacorde Rast (9 8 5 9), Uşşak = 8 + 5 + 9 + pentacorde Buselik (9 4 9 9) |
| 15 | Dastgah Shur | dastgah | 12 cases, 7 degrés | imposé | intervalles mesurés par H. Farhat, *The Dastgah Concept in Persian Music* (1990) : secondes neutres 135 et 160 c (la quinte « koron » variable est omise) |
| 16 | Dastgah Segah | dastgah | 12 cases, 7 degrés | imposé | notation koron de Vaziri (24-TET) |
| 17–19 | Raga Yaman, Bhairav, Bhairavi | raga | 12 cases, 7 degrés | imposé | rapports des 22 shrutis ; Bhairav avec Re et Dha *ati-komal* (256/243, 128/81) |
| 20 | 22 shrutis | raga | 22 / 1200 | Gamme | les 22 rapports justes usuels (1/1, 256/243, 16/15, 10/9, 9/8 … 243/128) |
| 21 | Série harmonique | juste | 8 / 1200 | tous | harmoniques 8 à 16 |
| 22 | Slendro | gamelan | 5 / 1208 | tous | moyenne de 28 gamelans javanais, Surjodiningrat, Sudarjana et Susanto (1972), d'après Sethares, *Tuning, Timbre, Spectrum, Scale* : 0 231 474 717 955 (1208) |
| 23–24 | Pelog bem, Pelog barang | gamelan | 7 / 1206 | imposé (5 notes) | pelog moyen de la même étude (d'après Sethares) : 0 120 258 539 675 785 943 (1206) ; *bem* = notes 1 2 3 5 6, *barang* = 2 3 5 6 7 (tonique sur la note 2) |
| 25 | Thaï 7-EDO | EDO | 7 / 1200 | Gamme | D. Morton, *The Traditional Music of Thailand* (1976) |
| 26–30 | 19, 22, 24, 31, 53-EDO | EDO | n / 1200 | Gamme | — (31 : Huygens 1691, Fokker ; 53 : Mercator, Holder) |
| 31 | Bohlen–Pierce | sans octave | 13 / 1901,955 (3/1) | Lambda (2 1 1 2 1 2 1 2 1) | Bohlen (1978), Mathews et Pierce (1988) |
| 32 | Carlos Alpha | sans octave | 15 pas de 77,965 c (1169,5) | Gamme | W. Carlos, « Tuning: At the Crossroads », *Computer Music Journal* 11/1 (1987) |
| 33 | Carlos Beta | sans octave | 19 pas de 63,833 c (1212,8) | Gamme | idem |
| 34 | Importé (Scala) | — | fichier | § 4 | — |

Les valeurs des tempéraments sont **calculées** depuis leur définition (cycles de quintes tempérées) et comparées par
les tests aux tables publiées (Scala `werck3.scl`, `vallotti.scl`, `kirnberger.scl`, Barbour) à 0,001 c près.

*Avertissements.* Les maqamat, dastgah et ragas sont des traditions **orales** : les intonations varient selon les
interprètes, les écoles, et même la direction mélodique (Sikah, Shur, Bhairav). Les valeurs retenues sont des
conventions d'écriture (24-TET, commas AEU) ou des mesures publiées. Les moyennes de gamelan viennent de seconde
main (Sethares citant Surjodiningrat et al.) : chaque gamelan a son propre accord.

---

## 4. Import Scala (.scl, .kbm)

- **Lecture robuste** (`parseScl`, `parseKbm`) : commentaires `!`, description éventuellement vide, BOM UTF-8, fins de
  ligne CR/LF, texte après la valeur, valeurs en cents (avec un point) ou en rapports `n/d` ou `n`, valeurs non triées
  ou hors période (ramenées dans la période, triées, doublons retirés). Erreurs (message court en français, numéro de
  ligne) : nombre de notes illisible ou absent, notes manquantes, rapport négatif/nul ou malformé, période nulle ou
  négative, plus de 128 notes. Aucune exception, aucune allocation.
- **Classement** : 12 pas sur une octave de 1200 c → accordage chromatique (ancré sur la tonique) ; sinon accordage à
  degrés, mode = tous les pas jusqu'à 12 notes, sinon la *Gamme*.
- **.kbm** : taille du motif, plage de touches, touche du milieu (degré 0), touche et fréquence de référence, degré
  d'octave formelle, table (`x` = touche muette). Pénombre étant centré sur la tonique, l'import d'un .kbm règle la
  **Tonique** (classe de la touche du milieu) et le **Diapason** (fréquence du La qui place la touche de référence à sa
  fréquence, borné à 400–480 Hz). La table s'applique au **jeu en direct** (clavier, MIDI) : une touche muette ne
  joue pas, le motif peut sauter des touches (gamme de 7 notes sur les touches blanches).
- **Persistance** : plugin — le texte .scl/.kbm est enregistré dans l'état (élément `TUNING`) ; navigateur —
  `localStorage["penombre-tuning-v1"]`.
- **Interfaces** : `window.PNB_TUNING.open()` (sélecteur de fichiers ; dans le plugin, sélecteur natif JUCE),
  `importFiles(fileList)`, `importText(scl, kbm, nom)`, `clear()`, `info()`. Le glisser-déposer de fichiers `.scl`/`.kbm`
  sur la page fonctionne partout. Protocole : `tuningImport`, `tuningOpen`, `tuningClear` → `tuning` (UI_BRIDGE.md).

---

## 5. Paramètres

| id | nom | rôle |
|---|---|---|
| `g.tuning` | Accordage | 0 = 12-TET, 1..33 la bibliothèque, 34 = Importé (Scala) |
| `g.tunamt` | Dosage | 0 = demi-ton 12-TET le plus proche, 1 = l'accordage (fondu ; modulable par LFO, appliqué à l'attaque) |
| `g.anchor` | Ancrage | Auto / Sur la tonique / Sur Do (accordages chromatiques) |
| `g.diapason` | Diapason | fréquence du La 4 (400–480 Hz) : 415, 432, 440, 442… |
| `g.mts` | MTS-ESP | Désactivé / Client / Maître (plugin, § 6) |
| `g.tonic`, `g.scale` | Tonique, Gamme | comme avant ; la tonique est le degré 0 de tout accordage |

La fréquence de la tonique (`tonicHz`) est donnée dans le message `tuning`.

---

## 6. MTS-ESP

La bibliothèque cliente/maître d'ODDSound (licence **0BSD**, vérifiée ; copie dans `third_party/mts-esp/`) est
compilée dans le plugin. Elle charge `libMTS` à l'exécution (installé par MTS-ESP Mini ou un autre maître) ; sans
elle, tout est sans effet.

- **Client** (par défaut) : quand un maître est présent **et** que l'Accordage est 12-TET, la hauteur de chaque
  touche 0..127 vient du maître (`MTS_NoteToFrequency`, interrogé à chaque bloc : les changements d'accord du maître
  s'entendent à la note suivante). Un accordage local choisi a priorité (recommandation n° 7 d'ODDSound).
- **Maître** : Pénombre publie la hauteur de ses touches 0..127 (`MTS_SetNoteTunings`, nom de la gamme) dès qu'elle
  change. Avec la sortie MIDI en mode *Touches*, n'importe quel synthé client MTS-ESP joue alors exactement
  l'accordage de Pénombre, même un accordage à degrés (dans les limites des 128 touches MIDI).
- État dans le message `tuning` : `mts` = 0 (aucun), 1 (suit un maître), 2 (maître).

---

## 7. Voix et cordes sympathiques

Les moteurs reçoivent des hauteurs fractionnaires (`Instrument::noteOn(float)`). L'harmonie leur parvient par
`Instrument::setHarmonyPitches(accord, gamme, période)` : notes de l'accord et gamme d'accord **accordées**, plus la
période en demi-tons. *Friction* place ses cordes sympathiques sur ces hauteurs exactes (repliées par la période) :
en Juste 5-limite la tierce sympathique est une vraie 5/4. L'ancienne `setHarmony` (classes de hauteur entières)
reste disponible ; l'implémentation par défaut de `setHarmonyPitches` l'appelle en arrondissant.

---

## 8. Limites connues

- En accordage à degrés, les chiffrages chromatiques des gabarits (♭VI en majeur, ♭II…) deviennent des degrés
  diatoniques du mode : la couleur chromatique vient de l'accordage lui-même.
- En 24-EDO, la *Gamme* ne choisit que des demi-tons ; les quarts de ton passent par les maqamat (12 cases).
- Registres des échelles sans octave : une période de Bohlen–Pierce couvre 19 demi-tons, deux valeurs voisines du
  paramètre *Octave* peuvent tomber dans la même période.
- Les accordages à grand nombre de pas (53-EDO) dépassent 128 touches : le mode *Touches* de la sortie MIDI et le
  maître MTS-ESP ne couvrent que les touches 0..127 (≈ 2,4 octaves) ; MPE et MTS SysEx n'ont pas cette limite.
- Le .kbm n'est utilisé que pour le jeu en direct et la référence (tonique, diapason) ; les notes générées suivent le
  modèle centré sur la tonique.
- `Dosage` et `Diapason` s'appliquent à l'attaque des notes (pas de reaccord des notes tenues).
