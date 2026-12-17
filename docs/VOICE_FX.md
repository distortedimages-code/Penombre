# Effets de voix (`tN.vfx.*`)

Chaque piste a ses effets de voix, qui font partie du son et des presets (docs/MOTEURS_V2.md) :
**couleur → chorus → réverbération**, au taux de l'hôte, après le moteur (et son décimateur) et le *Corps*, avant le
niveau, le pan et les départs vers les effets globaux. Code : `core/src/fx/voice/` (`VoiceFx`, `VoiceColour`,
`VoiceChorus`, `VoiceReverb`, `VfxCommon.h`). Tests et mesures : `tests/test_voicefx.cpp` (avec `tests/vfx/`).
Démonstrations : `renders/vfx_mp3/`.

## Paramètres

| id | Nom | Plage | Défaut | Notes |
|---|---|---|---|---|
| `chorus` | Chorus | Off, Chorus I, Chorus II, Ensemble, Dimension, Vibrato | Off | choix (pas de LFO) |
| `chrate` | Chorus rate | 0,05–8 Hz | 0,6 | courbe logarithmique (skew 0,3) |
| `chdepth` | Chorus depth | 0–100 % | 50 | |
| `chmix` | Chorus mix | 0–100 % | 50 | puissance constante ; ignoré par Vibrato (100 % mouillé) |
| `color` | Colour | Off, Tape, Dust, Rotary, Tremolo, Halo, Swell | Off | choix (pas de LFO) |
| `coloramt` | Colour amount | 0–100 % | 50 | sens selon la couleur, voir plus bas |
| `colorrate` | Colour rate | 0–100 % | 50 | sens selon la couleur |
| `reverb` | Reverb | Off, Plate, Hall, Chamber, Wood Room, Cloud, Shimmer, Spring | Off | choix (pas de LFO) |
| `rvsize` | Size | 0–100 % | 50 | longueurs des retards (×0,5 à ×2 selon la salle) ; le T60 ne change pas |
| `rvdecay` | Decay | 0,2–30 s | 2,5 | T60 réel dans la bande d'octave 1 kHz (skew 0,27) |
| `rvpredelay` | Pre-delay | 0–250 ms | 12 | exact à l'échantillon |
| `rvdamp` | Damping | 0–100 % | 40 | T60(Nyquist)/T60(1 kHz) = 2^(−3,3·d), coude 7 kHz·2^(−1,4·d) |
| `rvlow` | Low decay | 0–100 % | 50 | T60(grave)/T60(1 kHz) = 2^((l−0,5)·2) : 0,5 à 2, plateau sous ~380 Hz |
| `rvmod` | Modulation | 0–100 % | 30 | modulation lente des retards et rotation de la matrice |
| `rvwidth` | Width | 0–100 % | 100 | 0 = mono (M/S) |
| `rvmix` | Reverb mix | 0–100 % | 25 | puissance constante : sec cos(m·π/2), réverbéré sin(m·π/2) |

Les trois choix ne sont pas modulables par les LFO (un changement fait un fondu entre unités) ; tout le reste l'est.
Chaque piste les enregistre dans un bloc `ParamBuilder` (préfixe `tN.vfx.`, page `Tn`, section `Voice FX`) placé
juste après ses moteurs ; `Engine::vfxParam(t, VfxP::…)` en donne l'indice, la mise en page JSON l'offset
(`tracks[t].vfx`).

**Comportement temps réel.** Aucune allocation ni verrou dans le fil audio (tout est alloué dans `prepare`).
Tous les paramètres sont lissés (réverbération : taille 0,15 s, décroissance 80 ms en log, amortissements 60 ms,
mélanges par rampes linéaires sur le bloc ; chorus et couleur : 50 ms et 30 ms). Les changements de type font un
fondu : chorus 50 ms, couleur 40 ms ; la réverbération coupe l'entrée de l'ancienne salle en 20 ms et la **laisse
résonner** pendant que la nouvelle démarre (deux réseaux FDN en alternance, une plaque, un ressort ; une troisième
salle FDN demandée pendant que les deux sonnent encore fait disparaître la plus ancienne en 30 ms). Les unités dont
l'entrée commence vide (lignes à retard) ouvrent leur entrée en 10–20 ms : pas de marche au démarrage.
Latence nulle pour le son sec ; Tape, Dust et Rotary passent par un retard modulé de quelques échantillons à
quelques millisecondes (le pleurage et l'effet Doppler l'exigent), le chorus retarde son seul chemin mouillé, la
réverbération a son pré-délai.

**Repos.** La chaîne entière est sautée quand tout est sur Off. Quand l'entrée est silencieuse depuis 100 ms, la
couleur et le chorus se taisent s'ils n'ont pas de queue (Halo et Swell sonnent encore ; le souffle de Tape et la
poussière de Dust s'éteignent par une porte : maintien 1 s puis fondu de 1,5 s) ; une unité de réverbération se
repose quand sa sortie est sous −130 dBFS depuis 0,2 s. Une entrée NaN ou infinie est remplacée par du silence
avant les boucles ; une unité dont la sortie deviendrait non finie est remise à zéro (jamais observé, y compris
sous fuzz). Pas de dénormaux : FTZ/DAZ côté natif (`ScopedNoDenormals` d'`Engine::process`), et côté WebAssembly
les queues s'arrêtent à −130 dBFS, bien avant le domaine dénormal (−760 dB).

## Réverbérations

### Le réseau (Hall, Chamber, Wood Room, Cloud, Shimmer)

Réseau à retards rebouclés (FDN, Jot & Chaigne 1991) de **16 lignes** :

- **Longueurs** géométriques entre un minimum et un maximum propres à chaque salle (Hall 29–97 ms, Chamber
  13–47 ms, Wood Room 7–29 ms, Cloud 63–181 ms, Shimmer 37–113 ms à Size 50 %), entrelacées (les paires tournées
  ensemble diffèrent), légèrement dispersées, puis **arrondies au nombre premier libre le plus proche** pour la
  taille en cours : en régime établi toutes les lectures sont entières (aucune perte d'interpolation dans la
  boucle). Size fait glisser les longueurs (0,3 s, lecture d'Hermite cubique pendant le glissement).
- **Absorption par ligne** (Jot & Chaigne 1991) : un plateau grave et un plateau aigu du premier ordre (transformée
  bilinéaire, coudes 380 Hz et 2,6–7 kHz) et un gain, ajustés pour que le signal qui parcourt `m` échantillons
  perde 60·m/(fs·T60(f)) dB avec T60 = Low decay × T60 au continu, T60 à Nyquist = Damping × T60. Le gain est
  ajusté (4 itérations) pour que la **moyenne en dB sur la bande d'octave 707–1414 Hz** égale la cible : c'est ce
  que mesure un T60 « à 1 kHz » par bande d'octave. Le gain maximal du filtre est vérifié < 1 sur une grille.
- **Matrice de rétroaction** M = P·D·H·R(t) : R(t) huit rotations de Givens d'angle lentement variable (matrice
  orthogonale variant dans le temps, Schlecht & Habets 2015 : les modes bougent sans changer l'énergie, donc sans
  toucher au T60), H Hadamard 16 normalisée (transformée rapide, 64 additions), D signes et P permutation fixes :
  H étant une involution (H·H = I), un signal reviendrait sinon sur sa ligne de départ après deux passages.
- **Sorties** : vecteur de signes « courbe » (fonction booléenne bent x1x2 ⊕ x3x4, spectre de Walsh plat) pour la
  gauche, le même multiplié par une ligne de Hadamard pour la droite (orthogonaux : gauche et droite décorrélées).
  Une ligne de Hadamard comme sortie aurait été repliée par la matrice sur une seule ligne, qui serait revenue à la
  sortie après son retard : c'était un écho flottant mesuré à 0,25 d'autocorrélation, corrigé.
- **Diffuseur d'entrée** multicanal (8 canaux) : 3 ou 4 étapes « retards différents par canal, inversions de
  polarité, Hadamard 8 » (sans perte) ; 8^4 = 4096 échos dans les premières dizaines de ms (Hall 4,3/9,1/17,7/31 ms ;
  Cloud 13/29/61/113 ms : une attaque douce qui s'épanouit). Les canaux alimentent les 16 lignes.
- **Réflexions précoces** (Hall, Chamber, Wood Room) : 8 à 12 prises d'une ligne commune, de plus en plus denses et
  faibles, alternant gauche et droite, mises à l'échelle par Size.
- **Chamber et Wood Room** ajoutent après chaque ligne un passe-tout de Schroeder (2–6 ms, |g| 0,55–0,6) « à pertes » :
  chaque chemin qui traverse son retard perd ce qu'un absorbant réparti perdrait pendant ce temps (donc le T60 reste
  exact) ; il double la densité modale de ces petites salles. Wood Room colore la sortie (+2,5 dB vers 260 Hz,
  −2 dB au-dessus de 4,2 kHz) et amortit davantage les aigus.
- **Modulation** (`rvmod`) : la moitié des lignes est modulée (sinus lent 0,05–0,67 Hz + dérive aléatoire, 3 à 18
  échantillons à 48 kHz selon la salle, lecture d'Hermite) et les rotations tournent (0,25 à 0,95 rad). Mesure :
  un sinus de 440 Hz traversant la salle ne bouge que de 0,1 à 0,3 cent (écart type par fenêtres de 100 ms) à 30 %.
- **Shimmer** : un mélange de 8 lignes, passe-haut 300 Hz, passe-bas 5 kHz (rien ne se replie au-delà de Nyquist
  après l'octave), est transposé d'une octave par deux têtes de lecture qui balaient une fenêtre de 50 ms (fenêtres
  de Hann complémentaires, interpolation d'Hermite), limité doucement (tanh) et réinjecté (gain 0,42 × 0,625) :
  chaque passage monte d'une octave et s'atténue dans les aigus, la boucle ne peut pas s'emballer.

### Plate

La cuve en huit de Dattorro (1997) : 4 passe-tout d'entrée (142, 107, 379, 277 échantillons à 29 761 Hz), puis
deux demi-cuves (passe-tout modulé −0,7 de 672/908, retard 4453/4217, absorption, passe-tout 0,5 de 1800/2656,
retard 3720/3163, absorption) rebouclées l'une sur l'autre, sorties par les 14 prises de la table 2 de l'article.
Apports de cette version :
- deux absorptions (plateaux + gain) par demi-cuve, et **des passe-tout à pertes** : sans cela, les passe-tout de la
  cuve (gain 0,7 tous les 22 ms) recirculaient sans perte et imposaient un plancher au T60 (≈ 0,7 s mesuré) ;
- les prises sont pondérées par la perte qu'un absorbant réparti aurait appliquée à leur position (pas de plateau
  d'énergie pendant les 120 premières ms) ;
- un diffuseur à 4 canaux (2,3/5,1/9,7 ms) après les passe-tout d'entrée : deux entrées différentes pour les deux
  demi-cuves et une attaque immédiatement dense (densité d'échos 0,9 atteinte en 23 ms, contre 180 ms sans) ;
- Size met la cuve à l'échelle (×0,66 à ×1,5, lectures d'Hermite).

### Spring

Deux ressorts (gauche, droite) d'après Välimäki, Parker & Abel (2010) et Parker (2011), calculés vers 24 kHz
(décimation par 2 à 44,1/48 kHz, par 4 à 88,2/96 kHz ; filtres de Butterworth d'ordre 6). Chaque ressort est une
boucle de deux demi-parcours : 30–32 passe-tout étirés H(z) = (a + z^−K)/(1 + a·z^−K) (a ≈ 0,6, K = 3 : transition
fC ≈ 4 kHz) puis un retard de 21 ou 26,5 ms (×0,6 à ×1,6 selon Size). Le temps de groupe de la cascade croît de
~1 ms près du continu à ~17 ms près de fC : chaque passage est un « chirp » montant (les graves arrivent les
premiers), et la dispersion s'accumule avec la distance parcourue (le premier écho est moins dispersé que les
suivants). Le transducteur de sortie est à mi-boucle (premier écho après un aller, puis tous les allers-retours).
Passe-bas d'ordre 2 à 0,97·fC dans la boucle (les répliques de la cascade au-dessus de fC s'éteignent), absorption
calculée sur le temps de groupe réel à 1 kHz (cascade + retard + filtre), passe-haut 150 Hz à l'entrée, bosse de
+3 dB à 1,7 kHz et passe-bas 4,8 kHz à la sortie, légère modulation du retard. Non modélisés : la non-linéarité
du ressort (le « boing » des attaques très fortes) et les chirps au-dessus de fC.

### Niveau

L'énergie de la réponse impulsionnelle d'un réseau croît comme Σ g²/(1−g²) (g : gain par passage). Chaque unité
calcule cette quantité (moyenne sur quatre bandes du profil Damping / Low decay) et se normalise pour que l'énergie
mouillée vaille **≈ 0,3 à 2,5 s** (bruit blanc en entrée : réverbération pure ≈ −5 dB sous le son sec) et croisse
comme √T60 (une longue salle reste plus présente, sans écraser le son). Mesures : 0,24–0,30 à 2,5 s pour toutes les
salles ; 0,08–0,16 à 0,5 s ; 0,4–0,6 à 8 s ; 0,65–0,88 à 20 s.

## Mesures (tests/test_voicefx.cpp, 48 kHz)

T60 : intégration de Schroeder de la réponse impulsionnelle filtrée par bande d'octave (deux passe-bande RBJ),
droite entre −5 et −25 dB (T20). Densité d'échos : profil normalisé d'Abel & Huang (2006), fenêtre de Hann de
20 ms, temps où il atteint 0,9 depuis le premier son. Corrélation gauche/droite de la queue (de 0,15 s à 1,35 s ou
plus). « Flutter » : autocorrélation normalisée de la queue (décroissance retirée, spectre blanchi par sa moyenne au
tiers d'octave) entre 2 et 250 ms. « Pic » : spectre de Welch de la queue contre sa moyenne au tiers d'octave
(200 Hz–5 kHz) ; un bruit gaussien de même durée donne ≈ 3 dB.

| Salle | T60 demandé → mesuré à 1 kHz | Densité 0,9 | Corrélation G/D | Flutter | Pic |
|---|---|---|---|---|---|
| Plate | 0,5 → 0,55 (+9 %) · 1 → 0,91 (−9 %) · 2,5 → 2,56 · 8 → 7,90 | 22–35 ms | ≤ 0,03 | 0,10 | 5 dB |
| Hall | 0,5 → 0,48 · 1 → 1,00 · 2,5 → 2,54 · 8 → 7,88 · 20 → 19,8 | 48–67 ms | ≤ 0,06 | 0,13–0,15 | 4,8–5,3 dB |
| Chamber | 0,5 → 0,47 · 1 → 1,00 · 2,5 → 2,47 · 8 → 8,02 | 25–29 ms | ≤ 0,03 | 0,09 | 6,7 dB |
| Wood Room | 0,5 → 0,53 · 1 → 0,98 · 2,5 → 2,50 · 8 → 7,97 | 20–22 ms | ≤ 0,07 | 0,08–0,09 | 7,6 dB |
| Cloud | 0,5 → 0,49 · 1 → 1,01 · 2,5 → 2,44 · 8 → 8,01 · 20 → 20,0 | 15–29 ms | ≤ 0,02 | 0,10–0,11 | 3,1–4,3 dB |
| Shimmer | 0,5 → 0,48 · 1 → 0,95 · 2,5 → 2,55 · 8 → 8,18 · 20 → 21,2 (+6 %) | 12–14 ms | ≤ 0,05 | 0,09–0,12 | 3,9–4,6 dB |
| Spring | 0,5 → 0,53 · 1 → 1,00 · 2,5 → 2,47 · 8 → 7,90 | (13 ms*) | ≤ 0,01 | 0,04 | 5,2 dB |

Tous les T60 sont dans ±10 % (le test l'exige pour 0,5, 1, 2,5, 8 et 20 s, et pour Size 0 % et 100 % : écart
maximal 6,7 %). Le flutter et le pic sont vérifiés à 2,5 s et au-delà (limites 0,2 et 7 dB ; 9,5 dB pour les petites
salles). Damping 85 % : T60(4 kHz)/T60(1 kHz) = 0,14–0,45 (0,98–1,02 à 0 %). Low decay : T60(250 Hz)/T60(1 kHz) =
0,62–0,73 à 0 %, 1,39–1,60 à 100 %. Pré-délai : réponse décalée d'exactement 2400 échantillons à 50 ms (écart nul).
Width 0 : corrélation > 0,99. Changements de type pendant un sinus : dérivée seconde au plus 1,74 fois celle du son
établi (une plaque qui démarre est brillante), aucun clic. Fuzz (3 × 40 s de paramètres, types et entrées aléatoires,
impulsions, bruit, continu, +20 dB) : sortie finie, crête 18. Cloud à 30 s : la queue se repose après 42 s, aucun
dénormal.

\* La densité d'échos d'Abel & Huang n'a pas de sens pour un ressort : sa sortie est limitée à ~5 kHz (le filtrage
rend n'importe quel signal « gaussien ») et faite de chirps distincts, comme un vrai ressort.

### Processeur (une instance, 48 kHz)

| | natif (temps CPU du fil, blocs de 256) | WebAssembly (Node 22, `-O3 -msimd128`, blocs de 128) |
|---|---|---|
| Plate | 0,40 % | 0,54 % |
| Hall / Chamber / Wood Room | 1,03 / 1,03 / 1,07 % | 1,23 / 1,23 / 1,38 % |
| Cloud / Shimmer | 1,00 / 1,06 % | 0,95 / 1,09 % |
| Spring | 0,53 % | 0,60 % |
| Chorus I / II / Ensemble / Dimension / Vibrato | 0,20 / 0,38 / 0,29 / 0,21 / 0,05 % | 0,26 / 0,46 / 0,37 / 0,25 / 0,11 % |
| Tape / Dust / Rotary / Tremolo / Halo / Swell | 0,33 / 0,39 / 0,17 / 0,05 / 0,07 / 0,55 % | 0,41 / 0,44 / 0,21 / 0,08 / 0,16 / 0,50 % |

Machine partagée (4 cœurs, autres compilations en cours) : meilleur de 3 essais. Toutes les réverbérations sont sous
l'objectif de 1,5 % en natif ; en WebAssembly la Wood Room atteint 1,38 %. Pire cas, les six pistes avec réverbération,
chorus et couleur : ≈ 12 % d'un cœur.

## Chorus

Chorus I, Chorus II, Ensemble et Dimension sont faits de lignes à « seau » (BBD) modélisées d'après Raffel & Smith
(2010) : filtre anti-repliement et filtre de reconstruction (Butterworth d'ordre 4), sortie échantillonnée-bloquée
dont la perte d'aigus suit l'horloge (f_clk = étages / (2·retard) : elle bouge avec la modulation), compresseur 2:1
avant la ligne et expanseur 1:2 après (le souffle suit le signal, comme dans les appareils), souffle à −92 dBFS
avant l'expanseur (inaudible : −109 dBFS au-dessus de 4,5 kHz avec un son à −12 dB, rien sur un silence), saturation
douce. Les LFO dérivent légèrement (vitesse ±4 %, profondeur ±8 %).

- **Chorus I** : deux lignes (gauche, droite), triangle arrondi en opposition de phase, 3,3 ms ± 0,2–1,9 ms, 256
  étages, filtres à 9,5 kHz ; brillant et franc.
- **Chorus II** : quatre lignes, sinus, 5,2 ms ± 0,3–2,6 ms, un second LFO à 1,17× en quadrature, 512 étages,
  7 kHz ; plus profond et plus sombre.
- **Ensemble** : trois lignes à 120° l'une de l'autre, chacune modulée par un LFO lent (`chrate`) et un rapide
  (9,5 × `chrate`, borné à 3–9 Hz), 1024 étages, 6 kHz : le chorus des machines à cordes.
- **Dimension** : deux lignes très peu modulées (± 0,06–0,34 ms à la moitié de la vitesse), croisées avec des
  polarités opposées ; élargit l'image sans bouger la hauteur (pas de variation mesurable sur des fenêtres de 100 ms).
- **Vibrato** : un retard propre (sans BBD) modulé en sinus, 100 % mouillé ; la profondeur est en cents
  (3 à 50 cents crête, indépendamment de la vitesse).

Mélange à puissance constante corrigée (k = 1/(1 + 0,12·sin(π·m))) : niveau mesuré à ±0,5 dB sur un bruit rose
(Dimension −1,8 dB).

## Couleurs

| Couleur | Amount | Rate |
|---|---|---|
| **Tape** | saturation (pré-accentuation +5 dB, tanh anti-repliée par primitive avec biais, petite mémoire de l'aimantation : boucle d'hystérésis approchée, désaccentuation), bosse de tête +2 dB à 75 Hz, coupure des aigus, pleurage et scintillement (jusqu’à ±0,24 % et ±0,07 %), souffle (≈ −80 dBFS efficace à 100 %, coupé par la porte) | vitesse du pleurage / scintillement (×0,5 à ×2 autour de 0,55 et 6,5 Hz) |
| **Dust** | bande qui se rétrécit (passe-haut 60→260 Hz, passe-bas 15→4,2 kHz), présence à 1,6 kHz, craquements résonants (1–12/s) et poussières (15–125/s) seulement pendant la musique, bruit de surface, image qui devient mono, ondulation de vitesse (jusqu'à ±0,35 %) | vitesse de rotation du disque (0,55 à 1,3 Hz : 33 à 78 tours) |
| **Rotary** | mélange (à 100 % : le haut-parleur seul ; au-delà de 65 % un peu de saturation du préampli) | sous 50 % lent (pavillon ~0,8 Hz, tambour ~0,67 Hz), au-dessus rapide (~6,8 et 5,9 Hz) ; inertie : pavillon 0,7 s à l'accélération / 1 s au freinage, tambour 3,5 / 4,5 s |
| **Tremolo** | profondeur | vitesse 0,4 à 12,8 Hz |
| **Halo** | niveau des cordes sympathiques | leur durée : 1,5 à 12 s |
| **Swell** | niveau de la queue qui s'épanouit | vitesse de l'épanouissement : 1,6 s (0 %) à 0,15 s (100 %) |

- **Rotary** (d'après Smith, Serafin, Abel & Berners 2002 ; Pekonen, Pihlajamäki & Välimäki 2011) : filtre de
  séparation de Linkwitz-Riley d'ordre 4 à 800 Hz ; pour le pavillon et pour chacun des deux micros (±57°), un chemin
  direct dont le retard suit la distance (rayon 15 cm : ±0,44 ms, effet Doppler), le gain la directivité
  (0,25 + 0,75·((1+cos θ)/2)^1,5) et le timbre l'orientation (passe-bas de 2,5 à 12,5 kHz), plus une réflexion
  sur la caisse en opposition de phase (+2,2 ms) ; pour le tambour (rayon 12 cm), Doppler et modulation
  d'amplitude plus douces ; résonances de caisse (+3 dB à 1,8 kHz pour le pavillon, +2,5 dB à 95 Hz pour le tambour).
  Mesure : passage de lent à rapide, pavillon 5,2 puis 6,4 Hz après 1 et 2 s, tambour 1,9 → 2,9 → 4,2 → 5,2 Hz :
  le tambour est bien plus lourd.
- **Tremolo** : trémolo « harmonique » — graves et aigus (Linkwitz-Riley à 650 Hz) modulés en opposition de phase
  (corrélation mesurée des deux enveloppes : −1,00) ; LFO un peu aplati aux sommets, vitesse qui dérive de ±3 %.
- **Halo** (effet original) : un banc de 4 à 24 résonateurs complexes du premier ordre (gain unité à la résonance),
  accordés sur les notes de l'accord en cours (`harmPitch_` du moteur, hauteurs accordées fractionnaires, période
  de l'accordage : fonctionne aussi en Bohlen-Pierce) sur quatre octaves (de −2 à +1 période, 40 Hz–3,5 kHz), chacun
  légèrement désaccordé (±1,5 cent) et placé dans l'image stéréo. Le son de la piste les excite comme il excite les
  cordes libres d'un piano dont la pédale est enfoncée : une note de l'accord fait fleurir sa note et ses octaves
  (−29 dBFS de résonance 0,2–0,6 s après un do4 sur un accord de do majeur), une note étrangère presque rien
  (−70 dBFS sur ré mineur). À chaque changement d'accord, un second banc est accordé et ouvre son entrée en 40 ms,
  l'ancien s'éteint en 0,6 s : pas de glissando, pas de clic.
- **Swell** (effet original) : une queue diffuse et sombre (réseau de 8 lignes, 23–71 ms, T60 5 s, diffuseur à 2
  étapes, modulation) nourrie en permanence par la piste, dont la sortie est **ducquée par les attaques** : une
  attaque (enveloppe rapide nettement au-dessus de l'enveloppe lente) la ferme en 15 ms, puis elle revient selon
  Rate. Elle s'épanouit derrière chaque note (−141 dBFS pendant l'attaque, −47 dBFS une seconde après sur un
  sinus de test).

## Limites, et ce qui n'a pas été vérifié

- **Je n'ai rien écouté.** Toutes les affirmations sur le son reposent sur des mesures (tests ci-dessus) et des
  spectrogrammes des rendus. Les réglages musicaux (couleur des salles, niveau du Shimmer, densité de la poussière,
  profondeur de l'Ensemble) sont à valider à l'oreille.
- Un réseau de 16 lignes a quelques dixièmes de mode par hertz, là où une vraie pièce en a des milliers : les
  petites salles (Chamber, Wood Room) avec une longue décroissance gardent une légère coloration modale (pic de
  6,7–7,6 dB contre ~3 dB pour un bruit idéal ; elles sont pensées pour des décroissances courtes). La modulation
  la réduit sans effet de chorus.
- La Plate courte (0,5–1 s) est au bord des ±10 % (+9 %, −9 %) : ses pertes sont concentrées en quelques points
  d'une longue cuve. Au-dessous de 1 s, sa queue n'est plus vraiment diffuse (le test de flutter ne s'applique qu'à
  partir de 2 s).
- Les niveaux mouillés suivent une loi en √T60 étalonnée par mesure (Plate : loi mesurée T60^0,7 compensée) ; avec
  des réglages extrêmes de Damping / Low decay ils s'en écartent de quelques dB.
- Tape : l'hystérésis est une approximation (biais + mémoire autour d'une tanh), pas un modèle de Jiles-Atherton
  (Chowdhury 2019) ; elle reste bon marché et sans repliement audible à la saturation modérée prévue.
- Rotary : une seule réflexion de caisse, pas de modèle de la grille ni de la pièce ; les vitesses sont celles
  publiées pour la cabine classique, à ±2 % de dérive.
- Spring : pas de non-linéarité ni de chirps au-dessus de fC ; deux ressorts seulement.
- Mesures de processeur sur une machine partagée : elles varient de ±15 % d'une exécution à l'autre.

## Sources

- J.-M. Jot, A. Chaigne, « Digital delay networks for designing artificial reverberators », 90th AES Convention, 1991.
- S. J. Schlecht, E. A. P. Habets, « Time-varying feedback matrices in feedback delay networks and their application
  in artificial reverberation », J. Acoust. Soc. Am. 138(3), 2015 ; et « On lossless feedback delay networks »,
  IEEE Trans. Signal Process. 65(6), 2017 (densité modale, matrices).
- J. Dattorro, « Effect design, part 1: reverberator and other filters », J. Audio Eng. Soc. 45(9), 1997.
- V. Välimäki, J. Parker, L. Savioja, J. O. Smith, J. S. Abel, « Fifty years of artificial reverberation », IEEE Trans.
  Audio Speech Lang. Process. 20(5), 2012.
- J. S. Abel, P. Huang, « A simple, robust measure of reverberation echo density », 121st AES Convention, 2006.
- V. Välimäki, J. Parker, J. S. Abel, « Parametric spring reverberation effect », J. Audio Eng. Soc. 58(7/8), 2010.
- J. Parker, « Efficient dispersion generation structures for spring reverb emulation », EURASIP J. Adv. Signal
  Process., 2011 ; J. Parker, S. Bilbao, « Spring reverberation: a physical perspective », DAFx 2009.
- J. S. Abel, D. P. Berners, S. Costello, J. O. Smith, « Spring reverb emulation using dispersive allpass filters in a
  waveguide structure », 121st AES Convention, 2006.
- C. Raffel, J. O. Smith, « Practical modeling of bucket-brigade device circuits », DAFx 2010.
- J. O. Smith, S. Serafin, J. Abel, D. Berners, « Doppler simulation and the Leslie », DAFx 2002.
- J. Pekonen, T. Pihlajamäki, V. Välimäki, « Computationally efficient Hammond organ synthesis », DAFx 2011.
- J. D. Parker, V. Zavalishin, E. Le Bivic, « Reducing the aliasing of nonlinear waveshaping using continuous-time
  convolution », DAFx 2016 (tanh anti-repliée par primitive).
- J. Chowdhury, « Real-time physical modelling for analog tape machines », DAFx 2019 (référence pour Tape).
- ISO 3382-1:2009 (T20, intégration de Schroeder) ; M. R. Schroeder, « New method of measuring reverberation time »,
  J. Acoust. Soc. Am. 37, 1965.

Aucun code tiers : tout est écrit d'après les articles.

## Démonstrations (`renders/vfx_mp3/`, MP3 192 kb/s)

Le moteur Mallets (célesta, kalimba ou verres) seul sur la piste 1, motif par défaut à 84 BPM, départs vers les
effets globaux coupés : seuls les effets de voix s'entendent. `00_dry_celesta` et `10_dry_glasses` sont les
références sèches ; `01`–`07` les sept réverbérations ; `11`–`15` les chorus ; `21`–`26` les couleurs
(`23_colour_rotary_slow_to_fast` : un LFO fait passer la cabine de lent à rapide et retour) ; `30`, `31` des
chaînes complètes (Tape → Ensemble → Cloud ; Halo → Plate). Réglages exacts : `renders/vfx_mp3/README.md`.
