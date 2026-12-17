# Voices — voix chantée et chœur en modélisation physique

Moteur n° 3 de Pénombre (`core/src/engines/voices/`, `kId "voices"`, nom d’interface « Voices »). Une voix est une
**source glottique** (onde de débit Liljencrants-Fant) qui excite un **conduit vocal** (tube de Kelly-Lochbaum de 38 à
56 sections) prolongé par un **conduit nasal**, avec les gestes d’un chanteur autour : attaque, glissé, vibrato qui
arrive tard, effort vocal, ouverture de la mâchoire dans l’aigu, formant du chanteur, bouche fermée, consonnes douces,
chant diphonique. Un **chœur** de 2 à 16 chanteurs est fait de personnes toutes différentes.

Rien n’est échantillonné, rien n’est un banc de filtres de formants : les formants naissent de la forme du tube.

| Fichier | Contenu |
|---|---|
| `Voices.h`, `Voices.cpp` | le moteur (`pnb::Voices`) : paramètres, notes, chanteurs, chœur, contrôle, rendu, sortie |
| `VoicesModel.h`, `VoicesModel.cpp` | le modèle physique : glotte LF, articulation → aires, tube de Kelly-Lochbaum et conduit nasal, analyse fréquentielle exacte |
| `VoicesAreas.inc` | les fonctions d’aire ajustées (généré par `tests/engines/voices/fit_areas.py`) |
| `VoicesPresets.cpp` | les 16 presets |
| `tests/engines/voices/` | tests et mesures (`test_voices.cpp`, `VoicesRig.h`), ajustement des aires (`fit_areas.py`), figures (`plot_voices.py`), MP3 (`make_mp3.sh`) |

---

## 1. Le modèle

### 1.1 Source glottique

**Onde LF** (Fant, Liljencrants & Lin 1985). Dérivée du débit glottique sur une période T0 :

- phase ouverte, 0 ≤ t ≤ Te : `E(t) = E0 · e^{αt} · sin(ωg t)`, ωg = π / Tp ;
- phase de retour, Te < t ≤ T0 : `E(t) = −(Ee / (ε Ta)) · (e^{−ε(t−Te)} − e^{−ε(T0−Te)})`, avec `ε Ta = 1 − e^{−ε(T0−Te)}` ;
- débit net nul sur la période (∫E = 0), ce qui fixe α ; E(Te) = −Ee fixe E0.

La forme est pilotée par le seul paramètre **Rd** (Fant 1995, « The LF-model revisited ») :
`Ra = (−1 + 4,8 Rd)/100`, `Rk = (22,4 + 11,8 Rd)/100`, `Rg = Rk / (4 (0,11 Rd/(0,5 + 1,2 Rk) − Ra))`,
`Tp = T0/(2 Rg)`, `Te = Tp (1 + Rk)`, `Ta = Ra T0`. Les équations (ε par Newton, α par dichotomie) sont résolues une fois
pour 121 valeurs de Rd entre 0,3 (voix pressée) et 2,7 (voix soufflée) ; le signal est ensuite produit échantillon par
échantillon par récurrences exactes (rotation complexe pour la phase ouverte, exponentielle pour le retour), en temps
fractionnaire : la hauteur moyenne est exacte à la précision du flottant.

**Effort vocal.** L’effort (paramètre, vélocité, pression MPE) règle à la fois Rd (`Rd = 2,1 · 0,295^effort`, ×style, ×la
personne) et la force d’excitation Ee (+20 dB sur la course). La pression sous-glottique (enveloppe « drive » d) fixe
l’**amplitude de débit**, et Ee en découle : `Ee = Up / (T0 · up(Rd))` (Fant : Rd ∝ Up / (Ee T0)). Une glotte plus
soufflée (début et fin de note, réglage Breath) a donc une fermeture plus faible pour le même débit, comme une vraie
voix — c’est ce qui rend les attaques douces sans « bosse ». Sous le seuil de phonation (d < 0,03) il ne reste que le
souffle.

**Jitter et shimmer**, tirés à chaque période (Life 50 % : σ = 0,55 % de la période et 3,5 % de l’amplitude ; ×(1 + 0,6
souffle), ×style ; Life 0 : nuls). **Bruit d’aspiration** : bruit blanc filtré (passe-haut 450 Hz, passe-bas 5,5 kHz),
modulé par le débit glottique normalisé (`fuite + (1 − fuite) · U/Up`), injecté à la glotte : il traverse le conduit et
prend la couleur de la voyelle.

**Interaction source-conduit.** La réflexion glottique varie pendant le cycle :
`rg = rg_fermée − (rg_fermée − rg_ouverte) · U/Up` (0,97 fermée ; 0,45 à 0,85 ouverte selon Rd) : la glotte ouverte
amortit les formants pendant la phase ouverte, comme dans la voix réelle (chanteur seul ; dans un groupe de chœur,
réflexion moyenne constante).

### 1.2 Conduit vocal : tube de Kelly-Lochbaum

Ondes de pression, une section = un échantillon de retard dans chaque sens, longueur de section `c / fs_tube`
(c = 350 m/s : 3,6 mm à 96 kHz). Jonction j entre les sections j−1 et j, aires A :

```
ρj = (A[j−1] − A[j]) / (A[j−1] + A[j])
w  = ρj · (R[j−1] − L[j])
R'[j]   = μj   · (R[j−1] + w)      (onde vers les lèvres)
L'[j−1] = μj−1 · (L[j]   + w)      (onde vers la glotte)
```

- **Glotte** : `R'[0] = μ0 · (rg L[0] + Z0 (1 + rg)/2 · U_source)` (source de débit d’impédance finie).
- **Lèvres** : réflexion `r(z) = −(1 − a)/(1 − a z⁻¹)`, passe-bas d’ouverture `fc = c / (2π rayon)` : un tube ouvert
  réfléchit tout aux basses fréquences et rayonne de plus en plus vers l’aigu (Levine & Schwinger : |r| ≈ 1 − (ka)²/2).
  Sortie = débit aux lèvres `A_lèvres · (p⁺ − p⁻)` ; la source étant la dérivée du débit, la sortie est la pression
  rayonnée.
- **Pertes** par section : `μ = e^{−π B(A)/fs}`, `B(A) = 22 Hz · √(3 cm² / A)` borné à [0,6 ; 3] × 22 Hz (pertes
  visqueuses et pariétales plus fortes dans les sections étroites).
- **Conduit nasal** (8,4 à 11 cm, profil d’après l’IRM de Dang, Honda & Suzuki 1994 : nasopharynx étroit, fosses
  nasales larges, narines), couplé au voile du palais (52 % de la longueur depuis la glotte) par une **jonction à trois
  ports** : `pJ = 2 (A1 p1 + A2 p2 + An pn) / (A1 + A2 + An)`, chaque onde sortante = `pJ − onde entrante`. La première
  section nasale a l’aire du port vélopharyngé (0 → 1,1 cm²). Pertes fortes (B = 140 Hz, surface des cornets). Le conduit
  nasal n’est calculé que lorsque le voile est ouvert ou que ses ondes ne sont pas éteintes.
- **Changements de forme** : les coefficients de réflexion glissent linéairement vers leurs cibles (rampe de 0,8 à 2 ms),
  et toutes les commandes d’articulation passent par des articulateurs lissés (voyelle 65 ms, lèvres / langue 40 ms, voile
  60 ms, larynx 80 ms, mâchoire 80 ms) : rien ne saute plus vite qu’un vrai articulateur.

**Vérification** : la réponse impulsionnelle du tube temporel coïncide avec le calcul exact par matrices de chaîne
(cylindres de longueur c/fs, impédance de rayonnement, pertes) à **0,0000 dB** près (3 classes × 6 voyelles × 6
fréquences) ; un tube uniforme de 17,5 cm donne 489 / 1467 / 2447 Hz (quart d’onde 500 / 1500 / 2500 Hz, moins la
correction d’extrémité).

### 1.3 Fonctions d’aire

**Source.** Le cahier des charges demandait les fonctions d’aire IRM publiées (Story 2008 ; Story, Titze & Hoffman
1996 ; Fant 1960). Elles n’étaient **pas téléchargeables** dans l’environnement où ce moteur a été écrit (accès réseau
refusé à `pmc.ncbi.nlm.nih.gov` et `sites.arizona.edu`), et je n’en connais pas les valeurs exactes de mémoire. Plutôt
que d’inventer des tables « de Story », les aires sont construites ainsi (`tests/engines/voices/fit_areas.py`) :

1. un **prototype** par voyelle (aire en cm² selon la distance à la glotte) qui reprend les descriptions articulatoires
   de ces études : lieu et degré de la constriction de la langue (palatale pour /i/ /e/ /y/, vélaire pour /u/,
   pharyngale pour /a/, uvulaire pour /o/), largeur du pharynx, ouverture et arrondissement des lèvres (la dernière zone
   d’un centimètre est soit le tube des lèvres protruses, soit l’évasement d’une bouche ouverte, pour garder une seule
   longueur par voix) ;
2. un **ajustement par moindres carrés** des log-aires en 17 points, pour hommes (17,8 cm), femmes (15,1 cm) et enfants
   (13,9 cm), afin que F1-F3 (et F4 de loin) du tube correspondent aux formants mesurés, avec une pénalité qui garde la
   forme proche du prototype, lisse, et dans les limites physiologiques (0,12 à 9 cm²). L’ajustement est fait
   conjointement aux taux de tube de 96, 48, 44,1 et 88,2 kHz.

Cibles (F1 F2 F3) : **Hillenbrand, Getty, Clark & Wheeler (1995)**, J. Acoust. Soc. Am. 97(5), tableau V, pour /a/
(« hod »), /e/ (« hayed »), /i/ (« heed »), /o/ (« hoed ») — hommes, femmes, enfants de 10-12 ans ; **Peterson & Barney
(1952)**, J. Acoust. Soc. Am. 24(2), pour /u/ (le /u/ très antériorisé des locuteurs de Hillenbrand n’est pas le « ou »
chanté) ; /y/ (« u » français) : moyennes approximatives de locuteurs français (Calliope 1989 ; Gendrot &
Adda-Decker 2005 : hommes ≈ 300 / 1800 / 2150 Hz), femmes et enfants mis à l’échelle comme /i/ — **valeurs citées de
mémoire, à vérifier**. Le script peut accueillir les vraies tables IRM comme prototypes dès qu’elles seront accessibles.

![Fonctions d’aire](aires.png)

**Types de voix** : Soprano = femmes × 0,99 ; Alto = femmes × 1,02 ; Ténor = hommes × 0,99 ; Basse = hommes × 1,03 ;
Enfant (voix de garçon) = enfants ; « Auto » choisit le type d’après la hauteur de chaque note (basse < Ré3, ténor <
Si3, alto < Sol4, soprano au-dessus) : un accord devient un chœur SATB. Chaque chanteur a en plus sa propre longueur de
conduit (σ ≈ 1,6 % à Wear 30 %).

### 1.4 Articulation

La **voyelle** est une position continue sur une ligne circulaire **A 0 · O 1 · Ou 2 · U 3 · I 4 · E 5 · (A 6)** ;
entre deux points, les log-aires sont interpolées (morphose dans le domaine des aires, pas des formants). « Ou » = /u/
(« oo » anglais), « U » = /y/ (« u » français). Par-dessus, dans l’ordre :

- **mâchoire / accord de F1** : dès que f0 approche F1 de la voyelle, le conduit s’ouvre vers « A » puis la bouche s’ouvre
  davantage ; les sopranos gardent F1 au-dessus de f0 jusque vers La5-Do6 (Sundberg 1975 ; Joliveau, Smith & Wolfe 2004) ;
- **formant du chanteur** (réglage Ring, style Classical) : épilarynx rétréci à 0,26 cm² et pharynx inférieur élargi
  (larynx abaissé) ; un épilarynx plus étroit que 1/6 du pharynx résonne seul vers 3 kHz et regroupe F3-F5
  (Sundberg 1974) ;
- **bouche fermée** (Hum) : le voile s’ouvre d’abord (voyelle nasalisée), puis la fermeture se fait aux lèvres (« Mm »), à
  la pointe de la langue (« N ») ou au dos de la langue (« Ng ») ; **Nasal** ouvre le voile sur les voyelles ;
- **attaques consonantiques** (Onset) : « M », « N » (fermeture de 75 ms, voile ouvert puis refermé), « L » (fermeture
  partielle latérale), « H » (souffle seul pendant 70-140 ms, puis la voix) ;
- **variation articulatoire de chaque note** : petite déformation lisse des log-aires (3 cosinus, σ 2,6 % à Life 50 %)
  et petit décalage de voyelle : la même voyelle n’est jamais exactement la même.

### 1.5 Ce que fait un chanteur

- **Hauteur** : dynamique du second ordre (Saitou et al. 2005, 2007) `c'' = −ω² c − 2ζω c'` sur l’écart en cents :
  attaque par en dessous (Scoop, 0 à 55 cents) avec un petit dépassement, **legato** (mode Legato) où la voix glisse
  d’une note à l’autre (ω = 3,6 / Glide, ζ ≈ 0,66 : dépassement de 25 cents pour 4 demi-tons, 90 % du chemin en
  105 ms) ; en legato, relâcher la note revient à la note encore tenue.
- **Vibrato** : 4 à 7 Hz, profondeur en cents, délai d’apparition puis fondu de 0,5 s, vitesse et profondeur qui
  dérivent (Drift 1/f), légère modulation d’amplitude ; chaque choriste a sa vitesse, sa profondeur et sa phase.
- **Dérive lente** de hauteur et d’intensité (Drift d’Organic), **flutter** (bruit lent 8 Hz), **mémoire** : une note
  répétée vite est attaquée plus directement.
- **Enveloppe** : pression sous-glottique en deux pôles en cascade (80 % après Attack ; −20 dB après Release, silence
  à −54 dB après 2,3 × Release) ; la note voisée naît et meurt dans le souffle.

### 1.6 Le chœur

« Singers » = 1 (soliste) à 16. **Chaque chanteur est une personne** : les traits viennent de l’individualité de
l’instrument (`Organic::keyGauss`, graine = piste), fixés pour la piste et dosés par **Wear** (0 = chœur homogène,
100 % = chœur amateur hétérogène) : longueur de conduit, forme glottique (Rd), souffle, vitesse et profondeur de
vibrato, justesse propre (dispersion d’intonation `Ensemble × 14 cents`, centrée : le chœur reste juste dans son
ensemble, Ternström 1991), précocité d’attaque (`Ensemble × 35 ms`), place dans le chœur, couleur de voyelle, style
d’attaque. **La note** (variation par note d’Organic) ajoute la performance du moment : écart de hauteur, retard,
effort, attaque, vibrato.

**Coût maîtrisé.** Les chanteurs sont répartis en **groupes de pupitre** (au plus 4 tubes par note en Haute, 3 en Éco) :
les chanteurs d’un groupe (voisins dans le chœur) partagent un conduit vocal, chacun garde sa glotte, sa hauteur, son
vibrato, son souffle. C’est légitime car le tube est linéaire : sommer des sources dans un même tube équivaut à des
tubes identiques. On perd seulement la différence de longueur entre voisins d’un même groupe et l’interaction
source-conduit individuelle. Les tubes de chœur (≥ 3 chanteurs) tournent à 44,1 / 48 kHz (sections de 7,3 mm) au lieu
de 88,2 / 96 kHz : les aires ont été ajustées pour ce taux aussi (erreur F1-F3 ≤ 8,4 %, tableau ci-dessous).

**Image stéréo** : l’étendue du chœur grandit avec le nombre de chanteurs (un duo se tient côte à côte, seize chanteurs
occupent la scène) ; chaque groupe arrive aux deux canaux avec un petit écart de temps (≤ 0,5 ms, comme un couple de
micros espacés) en plus du panoramique. **Niveau** : chaque chanteur est pondéré par `S^−0,68` (un chœur additionne des
voix presque indépendantes : son facteur de crête est plus élevé que celui d’un soliste).

### 1.7 Chant diphonique (style Overtone)

Khöömei / sygyt (Bloothooft et al. 1992 ; Adachi & Yamada 1999) : une constriction étroite de la langue (0,16 cm²)
découple une **cavité antérieure** fermée par une petite ouverture des lèvres ; sa résonance de Helmholtz est très
aiguë (largeur de bande 17 à 43 Hz selon OT focus, −20 dB à ±110 Hz). Le chanteur l’accorde sur un harmonique en
déplaçant la constriction et en fermant plus ou moins les lèvres (`f ≈ c/2π · √(A_lèvres / (V · l))`). Comme un vrai
chanteur, il **écoute** : une première estimation vient d’une table du tube nominal, puis une boucle de rétroaction
mesure la résonance réellement présente dans *son* tube (gain exact par matrices de chaîne autour de la dernière
estimation, affinage parabolique) et corrige la position de la langue (vitesse limitée : un balayage complet en 60 ms).
La cible : **Overtone** (numéro d’harmonique 4 à 16), **OT motion** (mélodie automatique dans une gamme pentatonique
d’harmoniques 6-13), **OT follow** (choisit l’harmonique qui tombe sur une note de l’accord en cours,
`setHarmonyPitches`, accordages microtonaux compris).

### 1.8 Taux internes, qualité, temps réel

- `oversampling()` : Éco = 1 (taux de l’hôte), Haute / Ultra = 2. À l’intérieur, deux bus : **tubes fins** (soliste,
  duo) à 88,2 / 96 kHz et **tubes de chœur** à 44,1 / 48 kHz, quel que soit l’hôte (diviseurs entiers : 192 kHz → 96 /
  48 kHz) ; chaque bus lent est suréchantillonné vers le taux interne (Hermite, 3 échantillons de latence, toute taille
  de bloc).
- Aires recalculées toutes les 0,8 ms pendant les attaques et 1,5 / 2 ms ensuite, **seulement si un articulateur a bougé**
  (une voyelle tenue ne coûte que le tube).
- Boucle de jonctions écrite pour la vectorisation (pointeurs `restrict`, SSE / NEON / wasm-simd128 automatiques).
- Aucune allocation ni verrou dans `setParams`, `noteOn`, `noteOff`, `process` (compté par le test). Tables statiques
  construites au premier `prepare()`.
- Vol de voix : 8 notes logiques, 12 voix physiques ; une voix volée s’éteint en 12 ms pendant que la nouvelle commence.
- Sortie : distance (absorption de l’air, 19 kHz → 4 kHz), niveau, filtre DC, limiteur de sécurité à −1,9 dBFS.

---

## 2. Paramètres

Première couche (huit commandes, `addLayer`) : **Model**, **Vowel**, **Breathiness** (souffle + / effort −),
**Intensity** (effort, ring, vélocité), **Choir** (chanteurs, ensemble, largeur), **Expression** (vibrato, délai −,
scoop), **Length** (attaque, relâche), **Space** (distance, largeur).

| Section | id | Nom | Plage (défaut) |
|---|---|---|---|
| Model | `model` | Model | Auto, Soprano, Alto, Tenor, Bass, Child (Auto) |
| | `style` | Style | Choral, Classical, Intimate, Overtone, Breath (Choral) |
| Source | `effort` | Effort | 0-100 % (45) |
| | `breath` | Breath | 0-100 % (25) |
| | `dynamics` | Velocity | 0-100 % (60) : effet de la vélocité sur l’effort et le niveau |
| Tract | `vowel` | Vowel | 0-6 : A 0, O 1, Ou 2, U 3, I 4, E 5, A 6 (0) |
| | `vdrift` | Vowel drift | 0-100 % (0) : la voyelle dérive lentement (nappes) |
| | `hum` | Hum | 0-100 % (0) : voile ouvert puis bouche fermée |
| | `humtype` | Hum type | Mm, N, Ng (Mm) |
| | `nasal` | Nasal | 0-100 % (0) |
| | `size` | Size | 85-115 % (100) : longueur du conduit (nouvelles notes) |
| | `ring` | Ring | 0-100 % (0) : formant du chanteur, ajouté au style |
| Articulation | `onset` | Onset | Soft, H, M, N, L |
| | `attack` / `release` | Attack / Release | 0,02-4 s (0,25) / 0,05-6 s (0,7) |
| | `scoop` | Scoop | 0-100 % (40) |
| | `glide` | Glide | 0,02-1 s (0,15) |
| | `mode` / `voices` | Mode / Voices | Poly, Legato / 1-8 (6) |
| Vibrato | `vibrato`, `vibrate`, `vibdelay` | Vibrato, Vib rate, Vib delay | 0-100 cents (25), 4-7 Hz (5,4), 0-2 s (0,45) |
| Choir | `singers`, `ensemble`, `width` | Singers, Ensemble, Width | 1-16 (1), 0-100 % (40), 0-100 % (70) |
| Overtone | `overtone`, `otmotion`, `otfollow`, `otfocus` | Overtone, OT motion, OT follow, OT focus | 4-16 (8), 0-100 % (30), non, 0-100 % (70) |
| Space | `distance`, `level` | Distance, Level | 0-100 % (20), −24..+6 dB (0) |
| Organic | `life`, `wear` | Life, Wear | 0-100 % (50), 0-100 % (30) |

**MPE** (`noteExpression`) : pression → effort et niveau (+6,6 dB de 0,2 à 0,9), timbre → voyelle (±1,5 position),
bend → hauteur exacte. **Styles** : Choral (fondu, léger), Classical (source efficace, formant du chanteur), Intimate
(doux, soufflé, proche), Overtone (pressé, khöömei), Breath (chœur de souffle : 20 % de voix, l’essentiel en air).

**Organic** : Life règle la variation par note (vélocité, effort, souffle, hauteur ±0,5 cent, retard, articulation,
vibrato, attaque) et l’irrégularité (jitter, shimmer, dérive, flutter) ; Life 0 = machine, notes identiques
(écart-type nul). Wear règle l’individualité des personnes du chœur et une petite erreur d’intonation propre à chaque touche.

## 3. Presets

| # | Nom | Catégorie | Description | Effets de voix |
|---|---|---|---|---|
| 1 | Pärt Boys | Choir | chœur de garçons, son droit, « ah » sombre | Hall 6,5 s, 36 % |
| 2 | Distant Women | Choir | douze femmes au loin sur « ou » | Cloud 9 s, 42 % |
| 3 | Soft Aah Choir | Choir | chœur mixte SATB (Auto) sur « ah » | Hall 4 s, 30 % |
| 4 | Ooh Choir | Choir | le même sur « ou » couvert | Hall 4,5 s, 32 % |
| 5 | Cathedral Mm | Choir | seize voix bouche fermée | Hall 8 s, 40 % |
| 6 | Intimate Solo | Soloist | voix de femme proche, soufflée | Chamber 1,6 s, 18 % |
| 7 | Tenor Line | Soloist | ténor lyrique legato | Plate 2,8 s, 22 % |
| 8 | Soprano Aria | Soloist | soprano classique, vibrato libre | Hall 3,2 s, 26 % |
| 9 | Boy Treble | Soloist | garçon soliste, presque sans vibrato | Hall 5 s, 32 % |
| 10 | Folk Voice | Soloist | voix simple, un peu nasale | Wood Room 1,2 s, 16 % |
| 11 | Steppe Overtones | Drone | chanteur diphonique, mélodie d’harmoniques | Hall 3,5 s, 24 % |
| 12 | Humming Basses | Drone | basses bouche fermée | Hall 4,5 s, 28 % |
| 13 | Ng Drone | Drone | trois voix sur « ng », langue mobile | Hall 5 s, 30 % |
| 14 | Whisper Choir | Breath | douze voix chuchotées | Cloud 7 s, 40 % |
| 15 | Breathy Altos | Breath | altos à peine au-dessus du chuchotement | Chamber 2 s, 22 % |
| 16 | Vowel Drift | Pads | six voix qui traversent lentement les voyelles | Ensemble léger + Cloud 6 s, 35 % |

Les réglages d’effets (`vfx.*`) sont prudents : les effets de voix étaient construits en parallèle et je n’ai pas pu
les entendre. Les niveaux des presets sont égalisés (rendus : −22,5 à −25,6 dBFS RMS).

---

## 4. Mesures

Toutes produites par `build/tools/penombre_test_voices` (tables `docs/voices/*.csv`, figures par
`tests/engines/voices/plot_voices.py`). Hôte 48 kHz, qualité Haute sauf mention.

### Formants (exigence ±10 %)

Pour chaque type de voix et chaque voyelle : (1) résonances exactes du tube que le moteur chante réellement, (2) **LPC
sur la sortie du moteur** excitée par un bruit blanc à glotte fermée (fonction de transfert dans la sortie), (3) LPC sur
la voix chantée à hauteur basse (indicatif : la LPC est biaisée par les harmoniques). Écart maximal sur F1-F3 :

| | tube | sortie (LPC) |
|---|---|---|
| Ténor (cibles hommes) | 2,3 % | 2,5 % |
| Basse (hommes ; tube 3 % plus long) | 6,1 % | 6,2 % |
| Alto (femmes ; 2 % plus long) | 5,3 % | 5,3 % |
| Soprano (femmes) | 3,1 % | 3,2 % |
| Enfant (enfants) | 3,7 % | 3,8 % |
| Éco (tubes à 48 kHz), tous types | 8,4 % | — |
| tubes de chœur à 44,1 / 96 / 192 kHz d’hôte | 8,4 % | — |

![Formants](formants.png)

### Hauteur, jitter, shimmer

- **Justesse** (Life 0, vibrato coupé, après l’attaque) : erreur maximale **0,005 cent** sur 18 notes dont des notes
  fractionnaires (43,37 ; 55,25 ; 58,81 ; 61,13 ; 66,66 ; 69,5 ; 72,37 ; 76,02), hôtes 44,1 / 48 / 96 / 192 kHz, Éco et
  Haute. Bend MPE de +2 demi-tons : −0,009 cent.
- **Jitter / shimmer** (source, Life 50 %) : jitter 0,70-0,75 %, shimmer 0,36-0,41 dB (basse, ténor, alto, soprano) ;
  shimmer mesuré sur la sortie (RMS par période) 0,29-0,36 dB ; Life 0 : 0,000 % / 0,000 dB ; Life 100 % : 1,35-1,46 %
  / 0,76-0,83 dB. Normes physiologiques : jitter < 1,04 %, shimmer < 0,35 dB (MDVP), voix chantées tenues 0,2-1 %.
- **Source LF** : H1−H2 de −4,0 dB (Rd 0,3, pressée) à +19,3 dB (Rd 2,7, soufflée), croissant ; débit net < 6·10⁻⁵.

![Source glottique](glotte.png)

### Niveau

- Soliste, vélocité 0,8 (5 types × 4 voyelles × 2 notes) : crête **médiane −15,4 dBFS** (−17,8 à −9,0 selon la
  coïncidence des harmoniques et des formants, comme une vraie voix).
- Vélocité 0,2 → 1,0 (alto) : crête −27,8 → −8,7 dBFS (19 dB), centroïde 816 → 909 Hz (plus brillant).
- **16 chanteurs × accord de 4 notes** : crête −5,2 dBFS à vélocité 0,8 sans limiteur ; à vélocité 1 et effort 80 %,
  +4,6 dBFS sans limiteur, tenu à −1,9 dBFS par le limiteur de sécurité.
- Rapport harmoniques / bruit (0-5 kHz) : 21 dB (réglage par défaut ; voix saines 15-25 dB), 11 dB à Breath 60 %, 13 dB
  pour le style Intimate, < 0 dB pour le style Breath.

### Organique : notes identiques

16 notes de même hauteur et vélocité (l’écart-type de 8 notes est incertain à ±27 %) :

| | Life 0 | Life 50 % | Life 100 % |
|---|---|---|---|
| Alto Ré4 — centroïde (écart-type) | 0,00 % | **1,38 %** | 2,46 % |
| Alto — hauteur | 0,00 cent | **1,70 cent** | 3,16 cents |
| Ténor Mi3 — centroïde | 0,00 % | **2,84 %** | 5,27 % |
| Ténor — hauteur | 0,00 cent | **1,39 cent** | 4,07 cents |

### Chœur

| chanteurs | 1 | 2 | 4 | 8 | 12 | 16 |
|---|---|---|---|---|---|---|
| corrélation G/D | 1,00 | 0,88 | 0,79 | 0,67 | 0,46 | 0,45 |
| fluctuation d’enveloppe (battements) | 7 % | 26 % | 34 % | 33 % | 32 % | 36 % |
| largeur de H4 (vibrato compris) | 16 ct | 22 ct | 19 ct | 20 ct | 19 ct | 20 ct |

![Chœur](choeur.png)

### Formant du chanteur, accord de F1, bouche fermée, diphonique, legato

- **Ring** : niveau 2-4 kHz relatif à 0-2 kHz, ténor : Classical −11,8 dB, Choral −19,7 dB (**+7,8 dB**), Intimate
  −17,5 dB (son souffle ajoute de l’aigu). Sur /a/, Ring 1 rapproche F4-F5 de F3 et les remonte de 5 à 9 dB.
- **Accord de F1** (soprano, « i ») : F1/f0 = 1,31 (330 Hz), 1,20 (440), 1,16 (523), 1,11 (659), **1,04 (880)**,
  0,95 (1047).
- **Bouche fermée** (ténor, posture « a ») : murmure 330 Hz (Mm), 375 Hz (N), 470 Hz (Ng) ; antirésonance de la
  branche orale fermée **980 Hz (Mm), 1290 Hz (N), 4770 Hz (Ng)** — Fujimura (1962) : 750-1250, 1450-2200, > 3000 Hz.
- **Diphonique** (basse, bourdon La1 110 Hz) : l’harmonique visé dépasse ses voisins de 13,7 / 15,5 / 15,9 / 17,2 /
  6,9 / 17,8 / 17,4 dB (harmoniques 6 à 12) ; OT follow sur l’accord Do-Mi-Sol (bourdon Do3, Overtone 7) choisit
  l’harmonique 8 (Do).
- **Legato** +4 demi-tons (Glide 0,15 s) : dépassement +25 cents, 90 % en 105 ms ; attaque Scoop 60 % : +2 cents,
  77 ms.

![Diphonique](diphonique.png)

### Robustesse

- **Stabilité** : 5 types × balayage de voyelles, bouches fermées, nasal, ring, à 44,1 / 48 / 88,2 / 96 / 176,4 / 192 kHz
  en Éco et Haute (60 rendus) : tout fini, tubes bornés. **Fuzz** : 30 rendus de paramètres aléatoires (dont extrêmes),
  notes fractionnaires, expression, changements brusques : sorties finies, crête ≤ −1,8 dBFS.
- **Clics** (énergie > 18 kHz par ms rapportée au 90ᵉ centile des 20 ms voisines ; une queue de voix coupée net
  donne 8,9 dB) : voix volée 0,9 dB ; relâche 3,3 ; sauts de voyelle 2,5 ; bouche fermée 3,2 ; style / modèle 2,4 ;
  chanteurs 1 → 12 : 3,5 ; ring / nasal / taille 3,4 ; legato 3,0 ; passage Poly → Legato avec un accord tenu 2,9
  (toutes les voix relâchées ensuite) ; attaques M N L H 2,4 ; mouvement diphonique 2,8 dB.
- **Temps réel** : 0 allocation pendant 2 s de chœur, diphonique, bouche fermée, legato, vols de voix et expression.

### Coût de calcul

Temps CPU du processus, meilleur de 3, hôte 48 kHz, sur un Xeon 2,3 GHz partagé avec d’autres tâches (charge
moyenne 4-5 sur 4 cœurs : les chiffres varient de ±25 % d’une exécution à l’autre).

| cas | Haute | Éco |
|---|---|---|
| 8 voix solistes | **3,5-4,5 %** (exigence ≤ 5 %) | 1,4-1,6 % |
| 8 voix solistes bouche fermée (conduit nasal) | 5,6-6,9 % | — |
| 12 chanteurs × accord de 4 notes | **4,3-4,9 %** (exigence ≤ 10 %) | 3,5-3,7 % |
| 16 chanteurs × accord de 4 notes | 5,0-5,1 % | — |
| 16 chanteurs × 8 notes (pire cas) | 9,6-9,8 % | — |
| un chanteur diphonique | 2,6-3,0 % | — |

(Plages sur quatre exécutions ; `cpu.csv` et la figure sont ceux de la dernière.)

WebAssembly : **non mesuré** (pas d’`emcc` dans cet environnement). Le code n’utilise que des boucles vectorisables
(`-msimd128` est déjà passé au cœur en wasm) ; à vérifier dans le navigateur.

![CPU](cpu.png)

---

## 5. Rendus

`renders/voices_mp3/` (192 kbit/s) : chaque preset sur une phrase en ré mineur modal (accords lents pour les chœurs,
mélodie pour les solistes, bourdons pour le diphonique), et des démonstrations : voyelles a-e-i-o-u-ou pour chaque type
de voix, la même mélodie par 1, 4 et 16 chanteurs, la même note huit fois (Life 50 %), chant diphonique (balayage puis
mélodie), bouche fermée Mm → N → Ng → « a », les styles Choral / Classical / Intimate / Breath sur la même phrase.

Les effets de voix (`vfx.*`) n’existaient pas encore dans cette branche : les rendus des presets ajoutent la
réverbération globale existante (Clouds, MIT) en départ pour approcher la réverbération du preset ; les démonstrations
sont sèches ou avec un peu de Clouds. `penombre_render out.wav 20 t5.mix.engine=3` fait jouer le moteur dans
l’instrument complet (vérifié : sortie finie).

Reproduire : `ninja -C build penombre_test_voices && build/tools/penombre_test_voices && sh
tests/engines/voices/make_mp3.sh && python3 tests/engines/voices/plot_voices.py` (depuis la racine ; `quick` pour la
version rapide, `only <test>...` pour un test).

## 6. Limites (honnêtes)

- **Je n’ai pas pu écouter.** Tout est jugé par mesures et par la littérature ; la beauté des presets reste à vérifier
  à l’oreille, en particulier : le grain du souffle, la profondeur du vibrato par défaut, l’équilibre bouche fermée /
  voyelle (la bouche fermée est presque aussi forte qu’une voyelle ouverte : −1,5 dB, plus fort que dans la réalité,
  choisi pour l’usage musical), et le diphonique (le bourdon grave reste ~14 dB plus fort que le sifflement ; le 10ᵉ
  harmonique de la basse ne ressort que de 6,9 dB).
- **Fonctions d’aire** : ajustées sur des prototypes articulatoires, pas les tables IRM elles-mêmes (non accessibles,
  voir § 1.3). Les formants sont justes à ±6 % ; les formes sont plausibles mais plus lisses que l’IRM (la constriction
  de /i/ est à 0,8 cm² au lieu de 0,2-0,4). Les cibles de /y/ sont citées de mémoire.
- **Longueur du conduit fixe pendant une note** (nombre entier de sections) : « Size », le type de voix et le nombre de
  chanteurs (donc la macro Choir) agissent sur les notes suivantes, pas sur une note tenue ; la protrusion des lèvres
  est modélisée dans une zone de longueur fixe.
- **Groupes de chœur** : les voisins d’un même pupitre partagent un conduit (même longueur, pas d’interaction
  source-conduit individuelle). Pas de sinus maxillaires (antirésonances nasales supplémentaires), pas de vibration
  des parois dépendant de la fréquence, pertes indépendantes de la fréquence.
- **Pas de paroles** : voyelles, bouche fermée et quatre attaques consonantiques douces seulement (pas d’occlusives ni
  de fricatives).
- **Organique** : à Life 50 % la variation du centroïde est de 1,4 % (alto) à 2,8 % (ténor) — les voix graves, dont le
  spectre est plus dense, y sont plus sensibles.
- **Coût** : mesuré sur une machine chargée ; WebAssembly non mesuré.

## Références

- Adachi S., Yamada M. (1999). An acoustical study of sound production in biphonic singing, Xöömij. JASA 105(5).
- Bloothooft G., Bringmann E., van Cappellen M., van Luipen J., Thomassen K. (1992). Acoustics and perception of
  overtone singing. JASA 92(4).
- Dang J., Honda K., Suzuki H. (1994). Morphological and acoustical analysis of the nasal and the paranasal cavities.
  JASA 96(4).
- Fant G. (1960). Acoustic Theory of Speech Production. Mouton.
- Fant G., Liljencrants J., Lin Q. (1985). A four-parameter model of glottal flow. STL-QPSR 4/1985.
- Fant G. (1995). The LF-model revisited. Transformations and frequency domain analysis. STL-QPSR 2-3/1995.
- Fujimura O. (1962). Analysis of nasal consonants. JASA 34(12).
- Hillenbrand J., Getty L. A., Clark M. J., Wheeler K. (1995). Acoustic characteristics of American English vowels.
  JASA 97(5).
- Joliveau E., Smith J., Wolfe J. (2004). Tuning of vocal tract resonance by sopranos. Nature 427.
- Kelly J. L., Lochbaum C. C. (1962). Speech synthesis. Proc. 4th Int. Congr. Acoustics.
- Peterson G. E., Barney H. L. (1952). Control methods used in a study of the vowels. JASA 24(2).
- Saitou T., Unoki M., Akagi M. (2005). Development of an F0 control model based on F0 dynamic characteristics for
  singing-voice synthesis. Speech Communication 46.
- Story B. H., Titze I. R., Hoffman E. A. (1996). Vocal tract area functions from magnetic resonance imaging. JASA
  100(1). — Story B. H. (2008). Comparison of magnetic resonance imaging-based vocal tract area functions obtained from
  the same speaker in 1994 and 2002. JASA 123(1).
- Sundberg J. (1974). Articulatory interpretation of the « singing formant ». JASA 55(4).
- Sundberg J. (1975). Formant technique in a professional female singer. Acustica 32.
- Ternström S. (1991). Perceptual evaluations of voice scatter in unison choir sounds. STL-QPSR 32(1).
- Thapen N. (2017). Pink Trombone (MIT) — inspiration pour la structure du tube et du conduit nasal ; aucun code repris.
