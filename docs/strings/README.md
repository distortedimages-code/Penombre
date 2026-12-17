# Strings — cordes frottées et pincées, du soliste au pupitre

Emplacement n° 1 des moteurs de Pénombre (`kId = "strings"`, `core/src/engines/strings/`). Huit instruments en
**modèles physiques par guides d'ondes**, joués par des **musiciens simulés** (archet, main gauche, oreille), de un à
seize par piste : chaque musicien est un instrument différent, avec son propre accord, son vibrato, ses coups d'archet
et sa place dans l'espace. Le moteur a été écrit à neuf (il ne cherche pas à retrouver le son de `Friction` ni de
`BowedString`) ; seules quelques idées physiques en ont été reprises (rapport des cordes à vide, corps modal).

| Fichier | Rôle |
|---|---|
| `Waveguide.h/.cpp` | corde frottée (`BowedWG`) et corde pincée (`PluckedSDL`) |
| `Body.h/.cpp` | corps de l'instrument : modes graves publiés + bande haute statistique, directivité |
| `Models.h/.cpp` | données des instruments (cordes, tessitures, archet, corps, étalonnage) |
| `Strings.h/.cpp` | le moteur : musiciens, voix, archet, main gauche, cordes sympathiques, pupitre |
| `Presets.cpp` | 16 presets |
| `tests/engines/strings/` | tests, mesures, rendus (`test_strings.cpp`, `StringsRig.h`), figures et MP3 (`*.py`) |

## Instruments

Choix « Model » (première commande) : **Violin, Viola, Cello, Double Bass, Viol** (basse de viole, cordes en boyau,
frettes), **Harp** (harpe de concert), **Nylon Guitar**, **Steel Guitar**. « Players » : 1 = soliste, 2 à 16 = un
pupitre. « Articulation » : **Arco**, **Spiccato** (coups d'archet courts, sautés ou détachés selon « Stroke » et la
durée de la note), **Pizzicato**, **Col legno** (battuto : le bois de l'archet frappe la corde), **Harmonics**
(flageolets naturels sur corde à vide, sinon artificiels à la quarte), **Tremolo** (archet). Sur les instruments
pincés, les articulations prennent leur sens de guitariste / harpiste : arco = pincé normal, spiccato = étouffé,
pizzicato = près du chevalet (« près de la table »), col legno = tambora, harmonics = harmoniques, tremolo = trémolo
de doigts.

## Physique

### Corde frottée (`BowedWG`)

Deux boucles d'ondes de vitesse se rencontrent à l'archet (McIntyre, Schumacher & Woodhouse 1983 ; Smith 1986) :
chevalet ↔ archet (longueur β P / 2) et archet ↔ doigt (le reste). Chaque boucle est une ligne à retard fractionnaire
(Lagrange d'ordre 3 ; linéaire pour les musiciens d'un pupitre) terminée par une réflexion `-g (1 - p) / (1 - p z⁻¹)` :
les pertes de la corde, réparties entre les deux extrémités, sont calculées à partir du temps de décroissance du
fondamental et d'un partiel aigu (corde à vide, corde appuyée par la chair du doigt, frettes de la viole). Le retard de
phase des réflexions à f0 est retiré des lignes : **la boucle fait exactement une période à la hauteur jouée** (notes
fractionnaires exactes, accordages microtonaux).

**Jonction de frottement.** La vitesse de la corde au contact vaut `v = v_h + Y f` (`v_h` : ondes incidentes,
`Y = 1 / 2Z`). Loi de frottement hyperbolique `μ(u) = μd + (μs − μd) v0 / (v0 + u)` (u : vitesse de glissement),
adoucie par un **modèle thermique simplifié de la colophane** (Smith & Woodhouse 2000 ; Woodhouse 2003 : le frottement
baisse quand le contact chauffe à chaque glissement ; constante de temps ≈ 1 ms) et modulée par un bruit de grain de
colophane. Adhérence tant que la force nécessaire reste sous `F μs` ; sinon la vitesse de glissement est la plus grande
racine de `u + c μ(u) = |v_h − v_b|` (une équation du second degré, solution exacte) ; hystérésis : un contact qui
glisse continue de glisser tant que cette racine existe (règle de Friedlander / McIntyre-Woodhouse).

**Crin de l'archet** (Pitteroff & Woodhouse 1998) : le ruban de crin est un ressort-amortisseur (K = 2·10⁴ N/m,
R = 3 N·s/m) en série avec le contact. Il s'intègre sans itération dans la même solution (l'archet est vu à la vitesse
`v_b + K y / R` à travers l'admittance supplémentaire `1 / R`). Mesuré : c'est lui qui rend les **changements d'archet**
propres (retour du mouvement de Helmholtz en 50–180 ms en moyenne au lieu de 70–500 ms sans) et qui élargit la plage de
forces jouable vers le bas.

**Ondes de torsion** (Woodhouse ; Serafin & Smith) : implémentées (deux boucles plus rapides et très amorties couplées au
contact) mais **désactivées** : avec un contact ponctuel, elles entraînaient un « couinement » de torsion (4 à 5 glissements
par période, au rapport des vitesses torsion / transversale) aux vitesses d'archet lentes. Un archet à deux points de
contact (largeur du ruban) a aussi été essayé puis retiré (glissements différentiels audibles en haute fréquence).

**Le musicien.** La force est exprimée par le nombre de Schelleng `φ = F (μs − μd) β / (2 Z v)` (φ ≈ 1 : force maximale
de Schelleng 1973). Mesuré sur le modèle : une fois établi, le mouvement de Helmholtz tient de `φ_min ≈ 0,0072 / β`
(F_min ∝ 1/β², comme Schelleng) à `φ_max ≈ 0,6` ; mais **depuis le repos** il ne s'établit que dans une bande plus
étroite (le problème d'attaque de Guettler 2002), autour de φ ≈ 0,5 pour β ≤ 0,15 et à condition que la force suive la
vitesse de l'archet. Le musicien simulé attaque donc dans cette bande, **écoute** (les glissements deviennent-ils
réguliers à la période ?), garde le poids d'attaque jusqu'à ce que la corde « parle », cherche lentement le bon poids si
elle ne parle pas, change d'archet si rien n'y fait, puis glisse vers la force de tenue choisie par « Pressure »
(position logarithmique entre φ_min et φ_max : 0 % = sous F_min, 100 % = au-dessus de F_max, régimes de Schelleng
accessibles). Il garde l'intensité quand il déplace le point de contact (vitesse ∝ √β), joue plus près du chevalet en
position haute, plus fort = archet plus rapide, un peu plus près du chevalet, un peu plus appuyé (plus brillant).

**Coups d'archet.** Attaque (vitesse en cosinus surélevé, force proportionnelle à la vitesse, un peu de « mordant » aux
attaques forte rapides), tenue avec **changements d'archet automatiques** quand l'archet arrive au bout (position le
long de la mèche suivie en mètres : violon 64 cm, violoncelle 70 cm…) : décélération à travers zéro avec le poids qui
tient la corde, puis nouvelle attaque dans l'autre sens, petit bruit de crin qui reprend la corde. **Alternance
tiré / poussé** d'une note à l'autre, poids du bras qui diminue vers la pointe. Relâchement : l'archet ralentit et
s'allège (Release), puis le doigt se relâche sur une corde appuyée (Let ring). Spiccato : coup court en cloche, l'archet
quitte la corde (rebond) ou reste dessus (détaché) selon « Stroke » et la durée de la note. Trémolo : coups alternés à
« Tremolo rate », irréguliers. Col legno : impulsion de force de 0,9 ms au point d'archet + trois modes du bois de la
baguette. Harmoniques : modèle équivalent — la corde vibre entre le chevalet et le nœud touché (ses modes sont ceux de la
grande corde qui ont un nœud au point de contact), terminaison par un doigt léger très absorbant dans l'aigu (son pur).

**L'oreille.** La période des glissements mesurée au contact corrige lentement la justesse (constante 0,25 s), comme le
fait un instrumentiste : l'aplatissement de hauteur dû au frottement (2–5 cents à force normale) est compensé ; la
correction apprise est mémorisée note par note pour les notes suivantes.

**Legato.** Sur une ligne monophonique (une note tenue ou relâchée il y a moins de 25 ms, intervalle ≤ octave) : pas
de nouvelle attaque, le doigt change (12 ms) ou glisse (portamento, 35 ms + 14 ms par demi-ton, limité à 250 ms, plus
ou moins souvent selon « Portamento ») avec un bruit de frottement du doigt.

### Corde pincée (`PluckedSDL`)

Deux boucles à retard unique, une par polarisation (verticale vers la table : couplée au corps, décroissance plus rapide ;
horizontale : plus lente, rayonne moins), de longueurs très légèrement différentes **de part et d'autre de la hauteur
visée** : battements et double décroissance (Weinreich 1977). Pertes de boucle à un pôle (Jaffe & Smith 1983 ; conception
à deux fréquences). Excitation : le doigt lâche la corde sur un temps de relâchement (chair ≈ 2,5 ms, ongle ≈ 0,5 ms,
plectre ≈ 0,15 ms ; au plus un tiers de période sur les cordes courtes) — impulsion de vitesse en cosinus surélevé et sa
réflexion (filtre en peigne du point de pincement, |sin nπβ|) (Cuzzucoli & Lombardo 1999 ; Evangelista & Eckerholm
2010), plus un court bruit d'ongle selon « Hardness ». Angle de pincement (répartition entre polarisations) variable à
chaque note. **Modulation de tension** : un pincement fort commence légèrement plus haut et redescend avec l'énergie
(Tolonen, Välimäki & Karjalainen 2000). Harpe : une corde par note (fil filé au grave, boyau au médium, nylon à l'aigu ;
pincée près du milieu), longues tenues (Le Carrou et al. 2009 ; Firth 1977).

### Corps (`Body`)

Deux parties, comme on décrit la réponse d'un instrument (Woodhouse 2014 ; Bissinger 2008 ; Gough 2007) :

* les **modes graves bien séparés**, chacun un résonateur avec sa fréquence, son Q et son rayonnement, tirés des données
  publiées : violon A0 (cavité), CBR, B1−, B1+, A1… ; violoncelle et contrebasse ; guitares d'après les pics de **mobilité
  au chevalet mesurée** des guitares Torres et flamenca de l'archive Zenodo 10.5281/zenodo.4604577 (les mêmes mesures que
  le « Corps » de Pénombre, CC BY 4.0). Chaque instrument (graine de la piste, du musicien) les décale de quelques % :
  deux violons ne sont jamais le même violon ;
* la **région dense (recouvrement modal)** : la force au chevalet, mise en forme par la **colline du chevalet** (pic large
  vers 2–3 kHz dû au balancement du chevalet sur la table : Jansson 2004, Woodhouse 2005) et la décroissance du
  rayonnement, traverse une courte réponse impulsionnelle de **bruit de velours** (impulsions éparses ±1 à décroissance
  exponentielle, Järveläinen & Karjalainen 2007) : son spectre a les pics et creux irréguliers d'une réponse modale
  dense (statistique de Rayleigh), pour quelques additions par échantillon.

**Directivité** : sous ~700 Hz le corps est un monopôle (même signal à gauche et à droite) ; au-dessus, chaque mode et
chaque impulsion rayonnent différemment vers les deux « micros ». Ainsi le **vibrato fait passer les partiels à travers
les résonances du corps, différemment de chaque côté** : la fluctuation d'amplitude et de timbre qui rend une corde
frottée vivante (Fletcher & Sanders 1967 ; Mellody & Wakefield 2000). « Distance » assombrit la bande haute et le direct
(hors axe, loin). Les musiciens d'un pupitre ont un corps allégé (6 modes, 16 impulsions par côté).

### Cordes sympathiques

Un banc de cordes non amorties, excitées par la somme des forces au chevalet et rayonnant par les corps : les **cordes à
vide** de l'instrument (« Sympathy »), pour la harpe les **cordes de la gamme** sur deux octaves (suivent
`setHarmonyPitches`, accordages microtonaux compris), et en option des cordes accordées sur **l'accord en cours**
(« Harmony strings », à la manière d'une viole d'amour).

## Organique

Couche commune `organic/Organic.h` :

* **par note** (`NoteVariation`) : vélocité, point de contact de l'archet ou de pincement, poids (dureté), micro-retard,
  erreur de justesse ; pour chaque musicien d'un pupitre, un tirage indépendant de même loi ;
* **la main gauche** : le doigt se pose à quelques cents de la note et **glisse vers la justesse** (0,1–0,2 s), plus
  la tendance fixe du musicien sur cette note (`keyCents` / `keyGauss`, échelle « Wear ») et, dans un pupitre, l'écart
  propre de chaque musicien (« Intonation spread », σ ≈ 10 cents × réglage) ; les cordes à vide de chaque instrument ont
  leur propre accord (cordes sympathiques) ;
* **vibrato** : démarre après l'attaque (« Vibrato onset », s'installe en 0,25–0,45 s), fréquence 5–6,5 Hz selon
  l'instrument et le musicien, irrégularité de fréquence et d'amplitude par `Drift` (1/f), légère asymétrie ; pas de
  vibrato sur une corde à vide (le musicien évite la corde à vide quand il veut du vibrato) ;
* **dérives lentes** (`Drift`) : justesse, poids de l'archet ;
* **traits de chaque musicien** (fixes pour l'instance) : vitesse et poids d'archet, point de contact, vitesse d'attaque,
  vibrato (fréquence, amplitude, attente), avance ou retard d'entrée, endroit de l'archet où il change ; mis à l'échelle
  par « Life » ;
* **Life 0** : notes identiques (le bruit de colophane est lui aussi rejoué à l'identique, chaque coup part du même
  endroit de l'archet).

**Pupitre.** Places réparties sur la largeur (ordre mélangé selon l'instrument), rangs de deux (pupitres) : les rangs du
fond sont plus faibles, plus sombres et arrivent plus tard (5,5 ms par rang), et un petit écart de temps entre les deux
micros (0,35 ms au plus, couple espacé) décorrèle les deux côtés bien plus qu'un simple panoramique. Entrées et
changements d'archet échelonnés. Niveau normalisé (+4 dB environ à 16 musiciens).

## Commandes

Première couche (`addLayer`) : **Model**, **Articulation**, **Pressure** (macro : pression + vitesse + colophane),
**Bow position** (0 = sul ponticello … 100 = sul tasto), **Expression** (macro : profondeur et départ du vibrato,
irrégularité, portamento), **Distance** (macro : distance, largeur, corps), **Players**, **Length** (macro : attaque,
relâchement, longueur du coup, résonance).

Sections : *Instrument* (Model, Players, Articulation) ; *Bow* (Pressure, Bow speed, Bow position, Rosin, Attack,
Release, Stroke, Tremolo rate, Legato, Portamento) ; *String* (Brightness, Pluck position, Hardness, Sympathy, Harmony
strings, Let ring) ; *Body* (Body, Body size, Distance, Width) ; *Vibrato* (Vibrato depth en % de celle de l'instrument,
Vibrato rate, Vibrato onset, Irregularity) ; *Section* (Intonation spread, Timing, Section width) ; *Organic* (Life,
Wear) ; *Output* (Level).

**Expression par note (MPE)** : pression → poids et vitesse de l'archet (dynamique), timbre → point de contact (vers le
chevalet), bend → hauteur. **Geste en direct** (page VOICE) : vitesse = vitesse d'archet (le changement de sens quand le
geste s'arrête puis repart devient un changement d'archet), position = point de contact (0 = côté chevalet), pression =
force.

**Qualité** : Éco = corps allégés partout et retards linéaires ; Haute = soliste en Lagrange 3, pupitres (≥ 3
musiciens) en linéaire ; Ultra = suréchantillonnage ×2, Lagrange 3 partout.

## Presets

| # | Nom | Catégorie | |
|---|---|---|---|
| 1 | Lament Cello | Soloist | violoncelle intime, vibrato qui s'épanouit après l'attaque, Hall |
| 2 | Distant Violin | Soloist | violon entendu du fond d'une salle |
| 3 | Close Violin | Soloist | violon tout près, archet léger sur la touche (flautando) |
| 4 | Viola Elegy | Soloist | alto sombre, cordes à vide sympathiques |
| 5 | Warm Section | Ensemble | 12 violons pour accords lents |
| 6 | Low Strings | Ensemble | 8 violoncelles |
| 7 | Tremolo Shadows | Textures | 10 altos, trémolo sul ponticello |
| 8 | Harmonic Veil | Textures | 8 violons en harmoniques |
| 9 | Gamba | Early | basse de viole, boyau, frettes |
| 10 | Harp Arpeggios | Plucked | harpe, cordes de la gamme sympathiques |
| 11 | Nylon Guitar | Plucked | guitare classique, chair et un peu d'ongle |
| 12 | Steel Strings | Plucked | folk, doigts, longue tenue |
| 13 | Pizzicato Section | Ensemble | 10 violons pizzicato |
| 14 | Basses Drone | Bass | 4 contrebasses, attaque lente |
| 15 | Col Legno Pulse | Textures | 8 violons col legno |
| 16 | Spiccato Ostinato | Ensemble | 8 violons spiccato |

Les presets fixent aussi les effets de voix (`vfx.reverb`, `vfx.rvmix`, `vfx.rvdecay`…, valeurs prudentes : je n'ai pas
pu les entendre, le module était construit en parallèle). Pas de chorus (les pupitres sont déjà larges).

## Mesures

Tout est produit par `build/tools/penombre_test_strings` (tableaux `docs/strings/*.csv`, figures par
`tests/engines/strings/plot_strings.py`). Hôte 48 kHz, qualité Haute sauf mention.

**Justesse** (`pitch.csv`, `justesse_attaque.png`) — 146 notes à hauteur fractionnaire (lo + 0,37 + 4,5 k), Life 0,
régime établi, comparées à la hauteur visée par le musicien : cordes frottées **pire écart 0,51 cent**, pincées
**2,1 cents** (battement des polarisations, modulation de tension), moyenne **0,41 cent**.

**Mouvement de Helmholtz** (`helmholtz.csv`) — 5 instruments frottés × tessiture (pas de 5 demi-tons) × vélocités
0,2 / 0,5 / 0,8 / 1 : **191 / 192 notes** à un glissement par période (la seule exception : ré1 de contrebasse, sous la
tessiture, corde détendue). Temps d'établissement moyen : violon 83 ms, alto 94 ms, violoncelle 145 ms, viole 159 ms,
contrebasse 208 ms (Guettler & Askenfelt 1997 : transitoires acceptés jusqu'à ~50 ms au violon, ~90 ms au violoncelle
pour un jeu soigné ; les notes graves parlent plus lentement).

**Régimes de Schelleng** (`schelleng.csv`, `schelleng.png`) — violoncelle ré3 et violon la4, Pressure × Bow position :
Helmholtz sur l'essentiel du plan ; **sul tasto + peu de pression = flautando** (centroïde 270 Hz au violoncelle contre
840 Hz en jeu normal ; 920 Hz contre 1710 Hz au violon) ; **ponticello** plus brillant ; **pression 100 %** : régime
« raucous » (moins d'un glissement par période, grincement) près du chevalet, glissements multiples sur la touche.

**Changements d'archet** (`bowchange.csv`) — retour du mouvement de Helmholtz : violon 52 ms (pire 244), alto 79 (273),
violoncelle 177 (820), contrebasse 169 (1071), viole 119 (459) en moyenne sur 36–45 changements.

**Corps** (`body_modes.csv`, `corps.png`) — modes de signature de l'instrument par défaut (graine de la piste 2) :

| Instrument | Mode | Publié | Modèle |
|---|---|---|---|
| Violon | A0 | 274 Hz (Bissinger 2008) | 270 Hz |
| Violon | CBR | 405 Hz | 409 Hz |
| Violon | B1− | 472 Hz | 470 Hz |
| Violon | B1+ | 541 Hz | 552 Hz |
| Violon | A1 | 460 Hz | 472 Hz |
| Alto | A0 / B1+ | 230 / 455 Hz | 230 / 468 Hz |
| Violoncelle | A0 / B1− / B1+ | 102 / 172 / 208 Hz (Bynum & Rossing) | 104 / 170 / 209 Hz |
| Contrebasse | A0 / corps | 58 / 98 Hz (Askenfelt) | 56 / 98 Hz |
| Guitare nylon | (1,1)₁ / (1,1)₂ / (1,1)₃ | 97 / 199 / 407 Hz (mobilités mesurées) | 100 / 195 / 409 Hz |
| Guitare acier | A0 / T(1,1) | 105 / 190 Hz (Rossing) | 105 / 187 Hz |

Colline du chevalet : violon 2,5 kHz, alto 2,1 kHz, violoncelle 1,5 kHz, contrebasse 0,9 kHz.

**Niveau** (`loudness.csv`) — une note à vélocité 0,8, toute la tessiture : entre −20 et −10 dBFS crête selon le registre
(étalonnage par registre, cible −15 dBFS) ; accords de 4 notes ff par 16 violons / violoncelles / contrebasses :
**−1,7 / −1,0 / −1,0 dBFS** (un limiteur de sécurité à −1 dBFS garantit l'absence d'écrêtage).

**Organique** (`organic.csv`, `organique_pupitre.png`) — 8 notes identiques (vélocité 0,7, 1,9 s, analyse 0,6–1,28 s) :

| | Life 0 % | Life 50 % | Life 100 % |
|---|---|---|---|
| Violoncelle ré3 : écart-type du centroïde | 0,00 % | 4,8 % (0,7 % sans vibrato) | 12,7 % |
| Violoncelle : écart-type de hauteur | 0,00 cent | 0,51 cent | 1,05 cent |
| Violon la4 : centroïde | 0,00 % | 3,4 % (1,8 % sans vibrato) | 5,2 % |
| Violon : hauteur | 0,00 cent | 0,54 cent | 1,08 cent |

Avec vibrato, l'écart de centroïde vient surtout de la phase et de l'ampleur du vibrato qui promène les partiels dans les
pics du corps (le scintillement d'une vraie corde) ; sans vibrato il est de 0,7–1,8 %. Life 0 : notes identiques à
l'échantillon près.

**Pupitre** (`section.csv`) — accord tenu de violons, corrélation gauche/droite : soliste 0,58 ; 2 musiciens 0,15 ;
4 : 0,26 ; 8 : 0,22 ; 12 : 0,28 ; 16 : 0,26 (le soliste a déjà sa directivité ; un pupitre est nettement plus large).

**Clics** (`clicks.csv`) — plus grand saut local de la dérivée seconde (× la médiane de ±60 ms) : vol de voix 2,7 ;
relâchements 2,6–3,1 (frottés), 8,7–11,6 (pincés : l'attaque d'un pincement est par nature un transitoire) ;
changements d'archet 4,2 ; sauts brusques de 12 paramètres pendant un accord 12,4. Volume de sortie lissé, retards et
vitesses rampés par échantillon.

**Robustesse** — fuzz : 60 rendus (44,1 / 48 / 96 / 192 kHz × Éco / Haute / Ultra × graines), paramètres, notes (10–120),
expression et gestes aléatoires : **toujours fini**, crête maximale 0,90. **Aucune allocation** dans `setParams`,
`noteOn`, `noteOff`, `process`, expression, geste, harmonie (opérateur `new` compté sur 3000 blocs).

**Coût** (`cpu.csv`, temps CPU du processus, un cœur, machine partagée) :

| Cas | Éco | Haute | Ultra |
|---|---|---|---|
| 8 notes tenues, violoncelle soliste | 0,91 % | 1,11 % | 2,42 % |
| 8 notes tenues, violon soliste | 0,92 % | 1,15 % | 2,41 % |
| pupitre de 12, accord de 4 notes | 5,3 % | 5,3 % | 12,7 % |
| pupitre de 16, accord de 4 notes | 7,3 % | 7,1 % | 17,7 % |
| harpe, 8 notes qui résonnent | 0,99 % | 1,06 % | 2,33 % |

WebAssembly : non mesuré (pas d'emscripten dans l'environnement de développement).

## Rendus

`renders/strings_mp3/` : chaque preset sur une courte phrase (mélodie lente pour les solistes, accords lents pour les
pupitres, arpèges pour harpe et guitares, ostinato pour pizzicato / spiccato / col legno) et des démonstrations :
soliste / 4 / 12 violons (`demo_section_*`), vibrato à travers le corps (`demo_vibrato_body` : la même note sans puis
avec vibrato), régimes de Schelleng (`demo_schelleng` : flautando → normal → ponticello → sul tasto appuyé → écrasé),
pizzicato de violoncelle, harmoniques, la même note huit fois avec Life 50 % puis 0 %, legato avec portamento, geste en
direct. **La réverbération des presets est une approximation** (convolution par une salle mesurée de `assets/ir`, au
mélange du preset, `make_mp3.py`) : les effets de voix réels n'existaient pas encore ; les démonstrations sont sèches.

Reproduire : `ninja -C build penombre_test_strings && build/tools/penombre_test_strings` (mesures + WAV dans
`build/strings_wav/`), puis `python3 tests/engines/strings/make_mp3.py` et `python3 tests/engines/strings/plot_strings.py`.
`penombre_test_strings only calibrate` recalcule les tables d'étalonnage par registre (`Models.cpp`).

## Limites (honnêtes)

* **Je n'ai pas pu écouter** : tout a été réglé par mesures (régime de glissement, justesse, spectres, centroïdes,
  spectrogrammes) et données publiées. Les équilibres de timbre (bruit de colophane, colline du chevalet, niveau des
  cordes sympathiques, effets de voix des presets) sont à vérifier à l'oreille.
* Contact ponctuel : pas de largeur du ruban de crin ; ondes de torsion désactivées (voir plus haut).
* Les notes sous la tessiture de la contrebasse (corde détendue) et quelques combinaisons extrêmes (sul tasto très
  appuyé) restent en glissements multiples ; quelques changements d'archet graves mettent jusqu'à ~1 s à retrouver un
  Helmholtz parfait (moyenne 120–180 ms).
* Harmoniques par modèle équivalent (la corde entre chevalet et nœud), pas de troisième segment.
* Un seul banc de cordes sympathiques partagé par tout un pupitre.
* Modifier Body / Distance / Body size recalcule le corps sans fondu (petites marches si on les automatise vite).
* L'écart de centroïde à Life 50 % avec vibrato (3–5 %) dépasse un peu la cible 1–3 % ; sans vibrato il y est.
* Ultra (×2) coûte cher en pupitre.

## Références

* M. E. McIntyre, R. T. Schumacher, J. Woodhouse, « On the oscillations of musical instruments », JASA 74(5), 1983.
* J. O. Smith, « Efficient simulation of the reed-bore and bow-string mechanisms », ICMC 1986.
* J. C. Schelleng, « The bowed string and the player », JASA 53(1), 1973.
* K. Guettler, « On the creation of the Helmholtz motion in bowed strings », Acta Acustica 88, 2002 ; K. Guettler,
  A. Askenfelt, « Acceptance limits for the duration of pre-Helmholtz transients in bowed string attacks », JASA 101, 1997.
* J. H. Smith, J. Woodhouse, « The tribology of rosin », J. Mech. Phys. Solids 48, 2000 ; J. Woodhouse, « Bowed string
  simulation using a thermal friction model », Acta Acustica 89, 2003.
* R. Pitteroff, J. Woodhouse, « Mechanics of the contact area between a violin bow and a string » I–III, Acta Acustica
  84, 1998.
* J. Woodhouse, P. M. Galluzzo, « The bowed string as we know it today », Acta Acustica 90, 2004 ; S. Serafin,
  « The sound of friction », thèse, Stanford 2004.
* J. Woodhouse, « The acoustics of the violin: a review », Rep. Prog. Phys. 77, 2014 ; G. Bissinger, « Structural
  acoustics of good and bad violins », JASA 124(3), 2008 ; E. V. Jansson, « Violin timbre and the picket fence », 2004 ;
  C. E. Gough, « The violin: chladni patterns, plates, shells and sounds », EPJ ST 145, 2007.
* E. Bynum, T. D. Rossing, « Holographic studies of cello vibrations », ISMA 1997 ; A. Askenfelt, « Eigenmodes and tone
  quality of the double bass », STL-QPSR 23(4), 1982 ; T. D. Rossing (éd.), « The Science of String Instruments »,
  Springer 2010.
* H. Fletcher, L. C. Sanders, « Quality of violin vibrato tones », JASA 41, 1967 ; M. Mellody, G. H. Wakefield, « The
  time-frequency characteristics of violin vibrato », JASA 107(1), 2000.
* G. Cuzzucoli, V. Lombardo, « A physical model of the classical guitar, including the player's touch », CMJ 23(2),
  1999 ; G. Evangelista, F. Eckerholm, « Player–instrument interaction models for digital waveguide synthesis of
  guitar: touch and collisions », IEEE TASLP 18(4), 2010.
* D. A. Jaffe, J. O. Smith, « Extensions of the Karplus-Strong plucked-string algorithm », CMJ 7(2), 1983 ;
  T. Tolonen, V. Välimäki, M. Karjalainen, « Modeling of tension modulation nonlinearity in plucked strings », IEEE TSAP
  8(3), 2000 ; G. Weinreich, « Coupled piano strings », JASA 62, 1977.
* J.-L. Le Carrou, F. Gautier, R. Badeau, « Sympathetic string modes in the concert harp », Acta Acustica 95, 2009 ;
  I. M. Firth, « On the acoustics of the harp », Acustica 37, 1977.
* H. Järveläinen, M. Karjalainen, « Reverberation modeling using velvet noise », AES 30th Conf., 2007.
* Mobilités de guitares : archive « Acoustical documentation of classical Spanish guitars… », Zenodo
  10.5281/zenodo.4604577 (CC BY 4.0), voir `assets/ir/LICENCES.md`.
