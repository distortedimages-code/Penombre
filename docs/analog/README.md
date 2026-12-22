# Analog — synthèse analogique modélisée au niveau des composants

Emplacement 7 du choix « Engine » (`core/src/engines/analog/`, `kId "analog"`, nom « Analog »). Quatre instruments,
tous faits de **cartes de voix** : chaque carte est un circuit différent (tolérances de ses composants tirées pour
l’instance, graine = piste), chaque note varie (couche organique `organic/Organic.h`), chaque cœur d’oscillateur dérive
avec sa température. Pas de nom de marque dans l’interface.

| Modèle (`model`) | Instrument | Filtre « Model » | Fichiers |
|---|---|---|---|
| 0 Poly 4-Pole | synthé polyphonique : 2 VCO par carte, cascade OTA 4 pôles, 2 contours RC, VCA OTA ; 1 à 12 cartes (8 par défaut), assignation tournante | cascade OTA | `VoiceCard.h`, `Analog.cpp` |
| 1 Poly 2-Pole | les mêmes cartes avec un filtre à variables d’état 2 pôles (LP → coupe-bande → HP) : cuivres et nappes chaudes | 2 pôles | idem |
| 2 Mono Synth | une carte jouée en monophonie : priorité à la dernière note, legato, portamento RC, accent et son condensateur, échelle à transistors | échelle | idem |
| 3 String Machine | machine à cordes « divide-down » : générateur d’octave supérieure, octaves verrouillées en phase, escaliers des diviseurs, un keyer par touche, formants Violin / Viola / Cello / Horn | (filtre de tonalité global) | `StringMachine.*` |

Le paramètre `filter` (Model, OTA Cascade, Ladder, 2-Pole) remplace le filtre du modèle (par exemple une basse
monophonique à 2 pôles, preset *Round Sub Bass*). Le **chorus** d’un poly et l’**ensemble** d’une machine à cordes
sont les effets de voix communs de la piste (`vfx.chorus` = Chorus I / II, Ensemble ; `docs/VOICE_FX.md`) : le moteur
ne les refait pas, les presets les règlent. Pourquoi c’est suffisant pour la machine à cordes : dans l’instrument
l’ensemble est déjà un module séparé placé après la somme des registres (trois lignes BBD modulées par deux LFO), c’est
exactement l’*Ensemble* des effets de voix ; il n’y a aucune interaction avec les keyers ou les formants à reproduire.
Aucune réverbération dans le moteur.

## 1. Les circuits

### 1.1 Cœur d’oscillateur (VCO)

*Rampe.* Le condensateur du cœur est chargé par le courant du convertisseur exponentiel et remis à zéro par un
comparateur. Phase φ ∈ [0, 1) = tension du condensateur ; incrément f/fs par échantillon. Formes tirées du même cœur :

- **dent de scie** 2φ − 1 ; **impulsion** = comparateur sur la rampe (haute si φ ≥ θ, θ = 0,5 + 0,45·`pw` + PWM du LFO,
  bornée à [0,03 ; 0,97]), couplée en alternatif (la composante continue, qui dépend de la largeur, est retirée comme
  par le condensateur de sortie) ; **triangle** = la rampe à travers un redresseur double alternance, 4|φ − ½| − 1 ;
  **sub** = bascule basculée par chaque remise à zéro (carré une octave plus bas) ; **bruit** blanc ;
- **synchronisation dure** : l’impulsion de remise à zéro du VCO 1 décharge aussi le condensateur du VCO 2 à
  l’instant exact (fraction d’échantillon) ;
- **temps de remise à zéro** : la décharge du condensateur (≈ 1–3 µs) allonge chaque période ; le réglage
  « HF track » de l’instrument compense la valeur nominale, l’écart propre à chaque carte reste :
  f_réelle = f / (1 + f·Δt_r), Δt_r = Wear × 0,5 µs × N(0,1). À Wear 100 % une carte peut être 2 à 4 cents fausse en
  haut du clavier, comme un vieux poly mal recalibré. La forme de la décharge (plus courte qu’un échantillon même à
  192 kHz : son effet spectral est < 0,05 dB sous 20 kHz) n’est pas modélisée, seule sa durée l’est.

*Limitation de bande.* Chaque discontinuité (remise à zéro, fronts de l’impulsion, bascule, synchronisation) reçoit un
**BLEP**, chaque coin du triangle un **BLAMP**, tirés de tables de sinus cardinal fenêtré de Kaiser (90 dB, phase
linéaire, bande passante 19 kHz et bande coupée dès 29 kHz à toutes les fréquences internes, 128 phases
fractionnaires interpolées) ; les corrections s’ajoutent à un anneau d’anticipation par carte (D = 15 échantillons à
48 kHz, 28 à 96 kHz : 0,3 ms). L’oscillateur ne replie donc jamais, et en Haute qualité (2×) les étages non linéaires
du filtre ont l’octave de marge dont ils ont besoin. Au début d’une note sur une carte au repos, l’anneau est
pré-rempli par l’oscillateur lui-même (D échantillons) : la première sortie est déjà le VCO en marche, jamais une
marche depuis le silence.

*Convertisseur exponentiel.* Hauteur de la carte (cents) = décalage + erreur d’échelle × octaves depuis Do4 + dérive
thermique + écart de la note :

| | σ à Wear 0 | σ ajoutée à Wear 100 % |
|---|---|---|
| décalage (VCO 1 et VCO 2, indépendants) | 0,25 ct | + 2,5 ct |
| échelle V/oct | 0,1 ct/octave | + 1,4 ct/octave |
| temps de remise à zéro (HF track) | 0 | 0,5 µs |

La **dérive thermique** est une marche aléatoire douce (classe `Drift`, ≈ 1/f, 0,045 Hz × tolérance de la carte) par
cœur, de Life × (0,4 + 1,6·Wear) cents, avec un terme d’échelle (+15 % par octave) : un convertisseur dont la
compensation en température n’est pas parfaite (le coefficient de l’échelle varie comme kT/q, −0,33 %/K non
compensé). Les deux VCO d’une carte dérivent indépendamment : leur battement change lentement.

### 1.2 Filtres (résolus sans retard, non linéaires)

Les trois cœurs sont écrits en intégrateurs trapézoïdaux à topologie préservée (Zavalishin), g = tan(π f_c/fs) (exact
à f_c pour le modèle linéarisé). Chaque non-linéarité tanh(v) est linéarisée en T·v autour du point de fonctionnement
de l’échantillon précédent (T = tanh(v)/v), puis la boucle de rétroaction est résolue exactement (méthode « cheap
non-linear zero-delay filter » de Mystran ; inconditionnellement stable pour T ∈ (0, 1]). La saturation est
l’approximant de Padé 3/2 de tanh, x(27 + x²)/(27 + 9x²), qui atteint 1 avec une pente nulle à |x| = 3 (à 2 % de
tanh) : une division, aucune branche.

- **Cascade OTA 4 pôles** (synthé polyphonique) : quatre intégrateurs OTA y′ = ω_c·tanh(entrée − y) à sorties
  tamponnées, VCA de résonance de la 4ᵉ sortie vers l’entrée avec son propre limiteur doux (k ≤ 4,12 ; auto-oscillation
  dès ≈ 97 %). Compensation partielle de la perte de graves due à la résonance (30 % : les graves s’amincissent encore,
  comme sur l’instrument).
- **Échelle à transistors** (Huovilainen 2004 ; D’Angelo & Välimäki 2013, 2014) : y_n′ = ω_c (tanh y_(n−1) − tanh y_n),
  étage d’entrée tanh(x − k·y₄), limiteur doux dans la contre-réaction ; compensation des graves 45 %.
- **2 pôles à variables d’état** : SVF TPT dont l’amortissement croît avec l’amplitude de la sortie passe-bande
  (R_eff = R + 0,12·bp² : les OTA des intégrateurs saturent), donc résonance douce et auto-oscillation modérée ; étage
  d’entrée saturant ; sortie LP → coupe-bande → HP (`mode2p`). R = (1 − r)^1,3 − 0,015 r⁴.
- **Accord en auto-oscillation.** Les étages saturés tirent l’oscillation propre de quelques cents vers le bas : un
  « trim » de suivi mesuré (+4,5 ct cascade, +6 ct échelle, en r⁸ : il n’agit qu’à fond de résonance) la remet au ton,
  et un gain de sortie (1 + 0,8 r³) garde l’auto-oscillation audible. Mesures §3.
- **Tolérances par carte** : fréquence de coupure σ = 0,02 + 0,12·Wear octave, résonance σ = 2 % + 10 %·Wear, plus la
  dérive de température des OTA (Life × (0,01 + 0,04·Wear) octave).
- **Coût.** La coupure est calculée tous les 4 échantillons internes (interpolée linéairement), et les cœurs de quatre
  cartes de même type sont calculés ensemble, en structure de tableaux (boucles sur 4 voies vectorisées : SSE natif,
  wasm-simd128) ; une carte qui change de type de filtre fait un fondu de 12 ms entre l’ancien et le nouveau cœur.

### 1.3 Contours et VCA

ADSR à condensateur : l’attaque charge vers 1,35 (au-dessus du seuil 1,0 du comparateur : montée presque linéaire,
légèrement convexe), déclin et relâchement exponentiels (le temps affiché = chute de 60 dB, comme dans les autres
moteurs) ; une nouvelle porte relance l’attaque **depuis la tension présente** (comportement du circuit : pas de saut
quand on rejoue une note qui s’éteint). Tolérances par carte : σ = 0,03 + 0,15·Wear (log) sur l’attaque, le déclin et le
relâchement. **VCA** OTA : la paire d’entrée sature doucement les crêtes d’un filtre très résonant (même saturation
de Padé, 1,6·sat(x/1,6)) ; tolérance de gain σ = 0,15 + 0,9·Wear dB ; **fuite** (bleed) : le VCA ne se ferme jamais tout
à fait, −86 dB à Wear 0 jusqu’à −60 dB à Wear 100 % (±30 % par carte), pendant la note et 0,25 s après la fin du
contour (puis la carte s’arrête : simplification pour le processeur, le reste serait inaudible).

### 1.4 Les cartes, l’assignation, les vols de voix

- **Assignation tournante** comme un vrai poly : la note suivante va à la carte libre suivante (une note répétée passe
  de carte en carte, mesuré §3) ; à défaut la carte relâchée la plus silencieuse, sinon la plus ancienne tenue. À Life
  0 (« machine »), une note répétée revient à la carte qui l’a jouée : notes identiques.
- **Vol de voix** sans clic : la carte volée s’éteint en 4 ms puis démarre la nouvelle note (l’assigneur d’un poly balaie
  son clavier toutes les quelques millisecondes : le retard est du même ordre). La même note rejouée sur sa carte
  relance le contour depuis son niveau.
- **Portamento** : chaque carte part de la hauteur qu’elle jouait (sur un poly qui tourne, chaque note glisse depuis
  ailleurs : la signature des polys anciens) ; mode Legato (seulement si une autre note est tenue) ou Always.
- **Image stéréo** : chaque carte a sa place (`spread`), plus le petit écart de la note.
- **Changement de modèle** : les cartes de l’ancien instrument s’éteignent en 10 ms avec leur propre modèle et leur
  propre filtre pendant que le nouveau démarre (mesuré sans clic).

### 1.5 Monophonique (Mono Synth)

Une carte, une pile de 16 notes, priorité à la dernière. Une note jouée pendant qu’une autre est tenue ne relance pas
les contours (déclenchement Single ; Multi les relance) et le CV de hauteur glisse par un circuit RC (temps affiché =
90 % de l’intervalle ; mesuré 0,09 / 0,21 / 0,51 s pour 0,08 / 0,2 / 0,5 s). En relâchant la note du dessus, la
hauteur revient à la note encore tenue. C’est ce que fait la ligne de basse de Pénombre (notes liées qui se
chevauchent, `BGlide`). **Accent** : au-delà de la vélocité 0,55, l’accent (proportionnel, `accent` × (v − 0,55)/0,45)
approfondit le contour du filtre (+50 % et +0,6 octave), raccourcit son déclin (jusqu’à −45 %), ouvre le VCA (+4 dB à
fond) et **charge un condensateur** (constante de décharge 0,35 s) qui ajoute 1,4 octave par unité de charge à la
coupure : des accents rapprochés montent les uns sur les autres (mesuré : 360 → 436 → 471 → 488 Hz de centroïde sur
quatre accents à 0,25 s).

### 1.6 Machine à cordes (String Machine)

- **Générateur d’octave supérieure** : une ligne maîtresse par classe de hauteur (Do9…Si9), toutes issues d’une même
  horloge (dans l’instrument : une horloge de ≈ 2 MHz divisée par des entiers). Chaque ligne est un compteur de phase
  entier sur 64 bits (32 bits fractionnaires) qui compte les demi-périodes ; une note est ce compteur divisé par une
  puissance de deux : **toutes les octaves sont verrouillées en phase**, sans battement entre elles, comme sur
  l’instrument (c’est l’ensemble qui apporte le mouvement). Les notes fractionnaires (accordages microtonaux) ont leur
  propre ligne (jusqu’à 24 classes à la fois) ; la hauteur est exacte. Vibrato du LFO et dérive lente sur l’horloge :
  toutes les notes bougent ensemble.
- **Diviseurs et escalier** : les sorties des bascules de la chaîne, sommées par des résistances pondérées en binaire
  (un convertisseur numérique-analogique du compteur), donnent un escalier de 2^b marches qui approche une dent de scie
  (b = 4, moins tout en haut pour que chaque marche reste limitée en bande) ; trois hauteurs par touche (16′, 8′, 4′ ;
  le 4′ se replie à l’octave du haut). Chaque marche reçoit un BLEP.
- **Keyer** par touche : un contact par hauteur (à chaque appui les résistances de contact diffèrent un peu : c’est la
  variation par note, σ = Life × (3,2 + 2·Wear) dB par contact ; plus les écarts fixes de chaque touche), et une
  enveloppe RC attaque / relâchement (`attack`, `release` : « crescendo » et « sustain » des machines à cordes).
  Vélocité réglable (les instruments n’en avaient pas ; 0 = orgue). Voicing : +2,5 dB/octave au-dessus de Do5.
- **Registres** (`violin`, `viola`, `cello`, `horn`) : les bus 16′ / 8′ / 4′ alimentent des réseaux de formants fixes,
  un par registre : passe-haut, trois résonances, passe-bas. Fréquences prises sur les modes de caisse des instruments
  à archet (mode d’air A0, modes de bois principaux B1, « colline » du chevalet) : violon 290 / 540 / 2900 Hz, alto 240 /
  430 / 2100 Hz, violoncelle 105 / 220 / 1250 Hz ; le cor : un étage à transistor qui écrête l’onde de façon asymétrique
  puis un formant large à 950 Hz (+8 dB). Ce sont des **valeurs estimées** d’après la littérature sur les violons
  (pas des relevés d’un instrument précis). Filtre de tonalité global (12 dB/oct) placé deux octaves au-dessus du
  bouton Cutoff.

### 1.7 Bruit, ronflement, MPE

Plancher de bruit des cartes (avant le filtre, −96 dBFS + 8·Wear dB ; il amorce aussi l’auto-oscillation) et de
l’étage de sortie (−104 dBFS + 8·Wear) ; ronflement d’alimentation 50 Hz et son ondulation redressée (100 Hz et
harmoniques) à −108 dBFS + 18·Wear dB, seulement pendant que l’instrument sonne : **valeurs estimées**, choisies
très basses. **MPE** : pression → coupure (+1,5 octave) et VCA (+50 %) ; timbre → coupure (±1,5 octave autour de 0,5) ;
bend → hauteur (machine à cordes : le diviseur de la touche reçoit sa propre horloge ; pression → niveau de la touche ;
timbre → balance 16′ / 4′).

## 2. Couche organique

| | Life (par note) | Wear (par carte / touche, fixe pour l’instance) |
|---|---|---|
| hauteur | ±0,8 × écart de note (σ 0,4 ct à 50 %), dérive thermique des cœurs | décalage, échelle, HF track des deux VCO |
| départ | phases des VCO libres (Life > 0), micro-retard 0–3 ms | — |
| timbre | coupure (1,6 × brillance), désaccord du VCO 2 (spread), bruit | coupure, résonance, largeur d’impulsion |
| contours | attaque × e^(−4·dureté), déclin et relâchement × déclin | constantes de temps |
| niveau | vélocité | gain du VCA, fuite |
| machine à cordes | résistance des trois contacts, attaque | gains des contacts, temps du keyer, gain de la touche |

## 3. Mesures (`tests/engines/analog/test_analog.cpp`, 48 kHz, qualité Haute sauf mention)

Tables complètes : `docs/analog/*.csv`. Tout est **mesuré** sur le moteur rendu (hôte simulé : blocs de 32 échantillons,
suréchantillonnage et décimation de l’application).

**Niveau** (vélocité 0,8, réglages par défaut de chaque modèle, crête dBFS de Do2 à Do7 par quintes ; mono Do1–Do5) :

| modèle | plage mesurée | écart max à −15 dBFS |
|---|---|---|
| Poly 4-Pole | −13,4 … −15,8 | 1,6 dB |
| Poly 2-Pole | −14,3 … −16,2 | 1,2 dB |
| Mono Synth | −12,4 … −15,3 | 2,6 dB |
| String Machine | −13,4 … −17,0 | 2,0 dB |

Vélocité (sensibilité par défaut 40 %, modérée) : poly 0,2 → −17,9 dBFS, 1,0 → −13,8 ; mono −17,7 → −11,6 (accent
compris) ; machine à cordes −15,8 → −13,1. La vélocité agit aussi sur la coupure (`velcut`).

**Hauteur** (Life 0, Wear 0 et 100 %, notes Do1 … La7 dont 60,37 et 61,5 ; l’erreur délibérée de la carte, connue,
est retirée) : écart max **0,04 cent** pour les quatre modèles (pic de Hann affiné, 0,75 s). Les tolérances
elles-mêmes (σ sur 8 cartes) : Wear 0 : 0,29 ct à Do4, 0,58 ct à Do7, coupure 1,0 % ; Wear 30 % (défaut) : 1,16 /
2,67 ct, 2,9 % ; Wear 100 % : 3,19 / 7,55 ct, 7,7 %.

**Filtres en auto-oscillation** (résonance 100 %, suivi de clavier 100 %, coupure = la note, aucun oscillateur ;
Do2 … Do7) :

| cœur | écart de hauteur | niveau |
|---|---|---|
| cascade OTA | −0,2 … +3,3 ct | −24,5 dBFS |
| échelle | −0,6 … +3,2 ct | −22,5 dBFS |
| 2 pôles | −2,0 … +0,3 ct | −12,1 dBFS |

Sans le trim de suivi (§1.2), mesuré avant correction : −4,5 / −6 ct (et −135 / −36 ct avec un limiteur de résonance
plus large : l’amplitude de l’auto-oscillation, donc la saturation des étages, fixe le désaccord).

**Repliement** (énergie hors des harmoniques entre 20 Hz et 20 kHz, relative à l’énergie harmonique, fenêtre de
Blackman-Harris, 65 536 points) :

| cas | Ultra (4×) | Haute (2×) | Éco (1×) |
|---|---|---|---|
| Do7 dent de scie, filtre ouvert | −90,3 dB | **−89,1 dB** | −48,8 dB |
| Do7 impulsion 25 % | −93,2 dB | −92,0 dB | −48,8 dB |
| Do7 dent de scie + VCO 2 synchronisé (+7 demi-tons) | −89,6 dB | −88,4 dB | −49,0 dB |
| Do7, Drive 100 %, coupure 8 kHz | −92,0 dB | −58,2 dB | −32,5 dB |
| Do6, échelle, résonance 60 % | −90,4 dB | −89,0 dB | −53,5 dB |

En Éco le repliement vient des étages non linéaires du filtre à 48 kHz (les oscillateurs eux-mêmes ne replient pas).

**Organique** (8 Do4 identiques, vélocité 0,7, espacés de 3 s ; centroïde sur 0,34 s après 50 ms, hauteur sur 0,75 s) :

| modèle | Life 50 % : σ centroïde | σ hauteur | cartes | Life 0 : σ centroïde |
|---|---|---|---|---|
| Poly 4-Pole (un VCO) | 2,70 % | 1,07 ct | 8 différentes | 0,00 % |
| Poly 2-Pole (un VCO) | 2,28 % | 1,07 ct | 8 | 0,00 % |
| Mono Synth (un VCO) | 1,68 % | 0,37 ct | 1 | 0,00 % |
| String Machine | 1,20 % | 0,04 ct | — | 0,00 % |

Avec le patch par défaut (deux VCO désaccordés de 6 ct) le centroïde varie de 6,6 à 12 % et la hauteur mesurée de
2,2 ct : les VCO libres commencent leur battement n’importe où (c’est le comportement réel d’un poly ; à Life 0 les
phases de départ sont fixes et les notes sont identiques). Le test vérifie donc la variation propre de la note sur un
VCO et rapporte le patch à deux VCO pour information.

**Cartes** : un accord Do3 Sol3 Do4 Mi4 joue sur les cartes 0 1 2 3 ; Sol4 répété six fois : cartes 4 5 6 7 0 1.

**Monophonique** : portamento (90 % de l’octave) 0,090 / 0,210 / 0,510 s pour 0,08 / 0,2 / 0,5 s ; accents §1.5.

**MPE** : bend +2 demi-tons → +201,2 ct (poly, mono ; le +1,2 est la tolérance de la carte à Wear 30 %), +200,0 ct
(machine à cordes) ; pression 0,8 : centroïde 857 → 1509 Hz et +3,3 dB (poly).

**Clics** (pic d’énergie au-dessus de 8 kHz par trames de 1 ms dans [−2, +15] ms autour de l’événement, relatif au pic
du son établi avant / après ; un maximum et non une moyenne : une dent de scie grave met ses aigus dans les trames qui
contiennent sa remise à zéro) — relâchements 2,2 / 3,0 / −0,2 / 0,0 dB, vols de voix (excès sur la même phrase sans vol)
−2,9 / −3,0 dB, sauts de paramètres (coupure, résonance, formes d’onde, drive, niveau, registre, **type de filtre**)
−0,5 … 2,2 dB, notes liées du mono 0,2 dB, changements de modèle pendant que ça sonne 0,0 dB. Limite 6 dB.

**Robustesse** : fuzz de 320 segments (paramètres, notes, expressions et modèles aléatoires, résonance et drive à
fond, 44,1 / 48 / 96 / 192 kHz, Éco et Haute) : sortie toujours finie, crête ≤ 1,0 (limiteur de sortie doux au-delà de
−1,9 dBFS). **Aucune allocation** dans `setParams`, `noteOn`, `noteOff`, `noteExpression`, `process` (compteur
d’`operator new`, quatre modèles). Pas de dénormaux : FTZ/DAZ côté natif, et les cœurs de filtre reçoivent toujours le
plancher de bruit (≈ −96 dBFS) pendant qu’une carte sonne.

**Processeur** (une instance, hôte 48 kHz, % d’un cœur ; natif : temps CPU du fil, meilleur de 3 ; WebAssembly :
Node 22, `em++ -O3 -msimd128`, emsdk 7.0.3, temps réel, meilleur de 3 ; machine partagée chargée, charge 6 à 12 sur
4 cœurs : ±15 %) :

| cas | natif Haute | natif Éco | wasm Haute | wasm Éco |
|---|---|---|---|---|
| Poly 4-Pole, 8 notes tenues (2 VCO) | **3,1 %** | 1,6 % | 4,9 % | 2,8 % |
| Poly 4-Pole, 8 notes, sync + impulsion + sub + bruit | 3,2 % | 1,6 % | — | — |
| Poly 2-Pole, 8 notes | 2,9 % | 1,5 % | 4,9 % | 2,7 % |
| Poly, échelle, 8 notes | 3,3 % | 1,6 % | 5,5 % | 2,5 % |
| Mono, une note | 0,9 % | 0,5 % | 1,3 % | 0,7 % |
| Machine à cordes, 8 notes, 4 registres | 2,5 % | 1,4 % | 2,8 % | 1,6 % |

(Colonnes wasm et natif de `docs/analog/cpu_wasm.csv` mesurées l’une après l’autre avec `bench_wasm.cpp` ; colonnes
natives de `cpu.csv` par le test.) Avant la vectorisation des filtres et le calcul de la coupure tous les 4
échantillons, le Poly 4-Pole coûtait 7,7 % en natif.

**Presets** (`penombre_audition analog`, moteur complet avec ses effets de voix, piste 1, niveau de piste −4 dB) :
crêtes de la phrase −3,4 … −10,0 dBFS, RMS −20,2 … −28,3 dBFS ; sortie sèche du moteur (`presets.csv`) toujours sous
−3,5 dBFS. Les octaves verrouillées de la machine à cordes s’additionnent en phase : ses presets ont un niveau plus bas.

## 4. Presets

| # | Nom | Catégorie | |
|---|---|---|---|
| 1 | Night Pad | Pads | deux dents de scie qui dérivent, cascade, longue montée, Chorus II, Hall |
| 2 | Slow Sweep | Pads | 4 pôles résonant ouvert et fermé par un LFO très lent, PWM, Chorus I, Cloud |
| 3 | Dark Drone | Drones | dent de scie + sub, 2 pôles errant (LFO aléatoire), vieil instrument, Tape, Cloud |
| 4 | Glass Pulse | Arps | impulsion pincée, contour court et brillant, Plate : arpèges |
| 5 | Felt Synth | Keys | triangle et un peu de dent de scie, filtre qui se ferme, Tape, Wood Room |
| 6 | Hollow Chords | Keys | impulsion et triangle, 2 pôles vers le coupe-bande, Dimension, Plate |
| 7 | Sine Bells | Bells | résonance de la cascade accordée sur chaque note, frappée par une dent de scie brève, Halo, Hall |
| 8 | Brass Dusk | Brass | deux dents de scie, filtre qui s’ouvre après l’attaque, vibrato tardif |
| 9 | Horn Choir | Brass | machine à cordes : cor et alto, Ensemble |
| 10 | Ensemble Strings | Strings | violons et altos, crescendo lent, Ensemble, Hall |
| 11 | Cello Section | Strings | violoncelles et altos, sombre, lent |
| 12 | Deep Pulse Bass | Bass | mono, échelle, dent de scie + sub, accents, portamento court |
| 13 | Round Sub Bass | Bass | mono, 2 pôles, triangle + sub : basse ronde et intime |
| 14 | Rubber Bass | Bass | échelle près de la résonance, accents qui montent, glissé élastique |
| 15 | Velvet Bass | Bass | dent de scie et impulsion à la quinte, contour lent, Tape |
| 16 | Lonely Lead | Leads | mono, deux VCO à l’octave, portamento sur chaque note, vibrato tardif |

L’extraction de basse de l’application applique le premier preset dont la catégorie ou le nom contient « bass » :
*Deep Pulse Bass* (vérifié par le test). Le premier preset (*Night Pad*) est celui qu’une piste reçoit en passant à ce
moteur.

## 5. Limites, ce qui est estimé, ce qui reste à écouter

- **Je n’ai rien écouté.** Tout le réglage musical repose sur des mesures (niveaux, centroïdes, profils d’harmoniques
  des basses, rapports côté/milieu, temps d’attaque des rendus). À vérifier à l’oreille : la beauté des presets, la
  quantité de dérive et de battement (Life, Wear), la profondeur de l’accent, la couleur des formants de la machine à
  cordes et de son cor, la luminosité des basses sur de petits haut-parleurs, le niveau de l’auto-oscillation.
- **Publié / mesuré / estimé.** Équations des filtres et des oscillateurs : publiées (sources). Hauteur, repliement,
  niveaux, clics, coût : mesurés ici. Amplitudes des tolérances, de la dérive, de la fuite, du ronflement, fréquences
  des formants de la machine à cordes, profondeur des accents : **estimées** (ordres de grandeur réalistes, pas des
  relevés d’instruments).
- Filtres : une linéarisation par échantillon (pas d’itérations de Newton) et une saturation de Padé au lieu de tanh ;
  coupure mise à jour tous les 4 échantillons internes. Trim de suivi en auto-oscillation étalonné par la mesure.
- Repliement en qualité Éco : −49 dB sur une dent de scie Do7 (étages du filtre à 48 kHz) ; en Haute avec Drive 100 %
  et coupure 8 kHz : −58 dB (−92 dB en Ultra, 4×).
- La décharge du condensateur n’est modélisée que par sa durée (hauteur), pas par sa forme.
- Machine à cordes : pas de fuite des touches fermées (organ « leakage »), pas d’enveloppe de filtre paraphonique,
  registres en réseaux fixes estimés ; le timbre MPE n’y change presque rien (balance des pieds).
- Monophonique : seulement la priorité à la dernière note.
- La fuite du VCA s’arrête 0,25 s après la fin du contour (sinon toutes les cartes tourneraient en permanence).
- `setHarmonyPitches` n’est pas utilisé (pas de résonance sympathique dans ce moteur ; le *Halo* des effets de voix le
  fait).
- Mesures de processeur sur une machine partagée très chargée (±15 %).

## 6. Sources

- A. Huovilainen, « Non-linear digital implementation of the Moog ladder filter », DAFx 2004.
- S. D’Angelo, V. Välimäki, « An improved virtual analog model of the Moog ladder filter », ICASSP 2013 ;
  « Generalized Moog ladder filter: Part II — explicit nonlinear model through a novel delay-free loop implementation
  method », IEEE/ACM Trans. Audio Speech Lang. Process. 22(12), 2014.
- T. Stilson, J. O. Smith, « Analyzing the Moog VCF with considerations for digital implementation », ICMC 1996.
- V. Zavalishin, *The Art of VA Filter Design*, rév. 2.1, 2018 (intégrateurs TPT, SVF, résolution sans retard).
- T. Voipio (« Mystran »), « Cheap non-linear zero-delay filters », forum KVR Audio, 2012 (linéarisation tanh(v)/v).
- E. Brandt, « Hard sync without aliasing », ICMC 2001 (BLEP à phase minimale ; ici à phase linéaire).
- V. Välimäki, J. Pekonen, J. Nam, « Perceptually informed synthesis of bandlimited classical waveforms using
  integrated polynomial interpolation », J. Acoust. Soc. Am. 131(1), 2012 ; F. Esqueda, V. Välimäki, S. Bilbao,
  « Rounding corners with BLAMP », DAFx 2016.
- T. Stilson, J. O. Smith, « Alias-free digital synthesis of classic analog waveforms », ICMC 1996.
- Paire différentielle et OTA : I_out = I_abc·tanh(V_in / 2V_T) (fiches techniques des OTA, modèle d’Ebers-Moll) ;
  convertisseur exponentiel : I_c = I_s·e^(V_be/V_T), V_T = kT/q (dépendance de l’échelle à la température).
- N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*, 2ᵉ éd., Springer 1998, ch. 10 ;
  E. Jansson, *Acoustics for violin and guitar makers*, KTH 2002 ; G. Bissinger, « Structural acoustics of good and bad
  violins », J. Acoust. Soc. Am. 124(3), 2008 (modes A0, B1, colline du chevalet : fréquences des formants).
- J.-M. Jot, A. Chaigne et al. : voir `docs/VOICE_FX.md` pour le chorus, l’ensemble et les réverbérations des presets.

Aucun code tiers : tout est écrit d’après les articles. Les tables BLEP / BLAMP reprennent la construction des anciens
moteurs du dépôt (`Poly60`, `Minotaure`).

## 7. Refaire les mesures et les rendus

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPENOMBRE_BUILD_PLUGIN=OFF && cmake --build build
build/tools/penombre_test_analog                 # tous les tests et mesures (≈ 45 s), tables docs/analog/*.csv
build/tools/penombre_test_analog quick only clicks fuzz   # quelques tests (params level pitch selfosc alias organic
                                                  # cards mono mpe clicks fuzz alloc cpu presets render)
build/tools/penombre_test_analog mp3 only render  # démonstrations : build/analog_wav/*.wav et renders/analog_mp3/demo_*.mp3
build/tools/penombre_audition analog renders/analog_mp3 mp3   # chaque preset, moteur complet, effets de voix
# processeur natif et WebAssembly (voir l'en-tête de tests/engines/analog/bench_wasm.cpp)
c++ -O3 -fno-math-errno -ffp-contract=fast -std=c++17 -Icore/src tests/engines/analog/bench_wasm.cpp \
    core/src/engines/analog/*.cpp core/src/engines/Macros.cpp -o build/analog_bench && build/analog_bench
source /opt/emsdk/emsdk_env.sh && em++ -O3 -msimd128 -fno-math-errno -ffp-contract=fast -std=c++17 -Icore/src \
    tests/engines/analog/bench_wasm.cpp core/src/engines/analog/*.cpp core/src/engines/Macros.cpp \
    -sENVIRONMENT=node -o build/analog_bench.js && node build/analog_bench.js
```

## 8. Rendus (`renders/analog_mp3/`, MP3 192 kb/s)

- `analog_NN_<preset>.mp3` : les seize presets sur la phrase de l’outil d’audition (accords et mélodie en la mineur ;
  ligne grave pour les presets *Bass*), moteur complet avec effets de voix.
- `demo_same_note_life50_then_life0` : la même note huit fois à Life 50 %, puis huit fois à Life 0.
- `demo_cards_rotating_chord_wear70` : un accord frappé six fois (Wear 70 %) : chaque fois sur d’autres cartes.
- `demo_filter_sweep_cascade_ladder_2pole` : balayage résonant (75 %) sur un Do2, cascade puis échelle puis 2 pôles.
- `demo_bass_glide_accent` : une ligne de basse avec notes liées et accents, *Deep Pulse Bass* puis *Rubber Bass*.
- `demo_string_machine_dry_then_ensemble` : deux accords de la machine à cordes, secs puis avec l’Ensemble et le Hall.
- `demo_wear0_then_wear100` : la même phrase sur un instrument neuf puis sur un vieil instrument.
- `demo_self_oscillating_ladder_melody` : l’échelle en auto-oscillation jouée comme un oscillateur (portamento).
