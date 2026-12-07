# Lames — modèles physiques de percussions accordées rares et de jouets

Moteur n° 9 de Pénombre (`kId = "lames"`, `core/src/engines/Lames.*` et `core/src/engines/lames/`).
Dix instruments rendus par **synthèse modale pilotée par la physique** : chaque note est un vrai objet (barre, tige,
lame, langue, champ de tôle, disque, coupe de verre) dont les modes viennent de la théorie des poutres de Timoshenko
(éléments finis) ou de mesures publiées, frappé ou pincé par un **contact non linéaire** (loi de puissance de Hertz /
feutre, hystérésis de Hunt-Crossley) résolu sans itération avec un bilan d'énergie garanti. Autour de chaque objet :
étouffoirs et mains, résonateurs d'air (tubes, boîtes, cavité de Helmholtz), caisse, grésillement (capsules qui
décollent), objets sympathiques, mécanique. Deux instruments peuvent être **mélangés** physiquement.

Aucun échantillon : tout est calculé.

---

## 1. Première couche (8 commandes) et réglages de détail

La page *Macros* montre huit commandes ; tout le reste est dans les pages de détail.

| Emplacement | Commande | Rôle |
|---|---|---|
| 1 | **Modèle** (`model`) | l'instrument |
| 2 | **Mélange** (`blend`) | 0 = l'instrument seul … 1 = le modèle B seul (B = « Auto » : le partenaire naturel) |
| 3 | **Frappe** (macro `m_strike`) | dureté du maillet / de l'ongle, dynamique, proximité du micro |
| 4 | **Position** (`position`) | point de frappe ou de pincement (0,3 = l'endroit habituel du modèle) |
| 5 | **Tenue** (macro `m_ring`) | résonance, amorti aigu, étouffoir, sympathie |
| 6 | **Caisse** (macro `m_body`) | caisse, résonateurs, mécanique |
| 7 | **Caractère** (macro `m_char`) | grésillement, battement, désaccord, couplage non linéaire |
| 8 | **Espace** (macro `m_space`) | largeur stéréo, distance du micro |

Réglages de détail (identifiants `tN.lames.<id>`) :

| Section | id | Nom | Plage (défaut) | Effet physique |
|---|---|---|---|---|
| Modèle | `model` | Modèle | 10 choix (Glockenspiel) | l'objet, son matériau, sa géométrie, son excitateur, sa caisse |
| | `modelb` | Modèle B | Auto + 10 (Auto) | second objet des mélanges |
| | `blend` | Mélange | 0..1 (0) | poids des deux objets |
| | `blendmode` | Type mélange | Parallèle / Morphose | deux objets sous un même contact / un objet intermédiaire |
| Excitation | `exciter` | Excitateur | Auto, Laiton, Plastique, Caoutchouc, Laine, Feutre, Bois, Doigt, Pouce, Ergot | masse, raideur, exposant, hystérésis du contact ; pinceurs |
| | `hardness` | Dureté | 0..1 (0,5) | raideur du contact ±1 décade, pertes, vitesse de glissement des pinceurs |
| | `position` | Position | 0..1 (0,3) | point d'excitation sur l'objet (formes modales) |
| | `dynamics` | Dynamique | 0..1 (0,5) | loi vélocité → vitesse de frappe / profondeur de pincement (exposant 0,6 .. 2) |
| | `variation` | Variation | 0..1 (0,25) | dispersion humaine : position, décentrage, vitesse |
| | `damper` | Étouffoir | 0..1 (0,3) | étouffoir / main posée au relâchement de la touche |
| Objet | `shape` | Forme | -1..1 (0) | géométrie autour de la valeur nominale du modèle (voir §2) |
| | `decay` | Résonance | 0..1 (0,5) | toutes les pertes ×4 .. ÷4 (T60 ÷4 .. ×4) |
| | `hfdamp` | Amorti aigu | 0..1 (0,5) | pertes structurelles ×2^u, pertes aiguës ×8^u |
| | `detune` | Désaccord | 0..1 (0) | désaccord de la touche (±25 cents) et des partiels |
| | `beat` | Battement | 0..1 (0,5) | paire d'objets désaccordés : 0 = seul, 0,5 = nominal du modèle, 1 = 8 Hz |
| | `nonlin` | Couplage | 0..1 (0,5) | non-linéarité quadratique de la coque (handpan) |
| | `modes` | Modes | 8..48 (28) | modes par objet |
| Corps | `body` | Corps | 0..1 (0,5) | caisse / coque / boîte |
| | `resonator` | Résonateur | 0..1 (0,5) | tubes, boîtes, cavité |
| | `resotune` | Accord réso | ±12 demi-tons (0) | accord des résonateurs d'air |
| | `buzz` | Grésillement | 0..1 (0,3) | capsules / pièces lâches (seuil d'accélération) |
| | `mech` | Mécanique | 0..1 (0,3) | chocs d'action, régulateur de la boîte à musique |
| | `sympathy` | Sympathie | 0..1 (0,3) | autres lames / champs accordés sur l'harmonie |
| Espace | `width` | Largeur | 0..1 (0,6) | image stéréo (deux micros virtuels sur l'objet) |
| | `proximity` | Proximité | 0..1 (0,5) | micro proche : plus de partiels aigus |
| Jeu | `voices` | Voix | 1..8 (8) | polyphonie |

Expression : **pression** MPE = main posée (sourdine progressive) — sur le kalimba, la main couvre le trou de la boîte
(effet « wah ») ; **glissé** (CC74) = accord des résonateurs d'air ; **bend** = hauteur. **Geste** (page BOW) : roulement
(re-frappes des notes tenues, cadence = vitesse, vélocité = pression, position = hauteur du doigt). **Harmonie** : accorde
les objets sympathiques.

---

## 2. Les instruments

Hauteur : le mode fondamental est exactement à la fréquence de la note (notes MIDI fractionnaires comprises) ;
les doublets dégénérés (tiges rondes, disques, verres) sont placés pour que leur moyenne pondérée — ce que l'oreille
entend — tombe juste.

| Modèle | Objet et physique | Excitateur « Auto » | Autour | Forme (-1 … +1) |
|---|---|---|---|---|
| **Piano jouet** | tiges d'acier rondes (Ø 4,2 mm) encastrées : console de Timoshenko, 1 : 6,23 : 17,3 (6,02 en haut : tiges épaisses), deux polarisations séparées par l'asymétrie du serrage (battements lents) | petit marteau de bois gradué (plus léger et plus dur vers l'aigu) | caisse en bois (8 modes) qui grésille, chocs de touches | serrage rigide … lâche |
| **Glockenspiel** | barres d'acier libres-libres (8,5 mm) : 1 : 2,73 : 5,3 en bas, 2,64 en haut ; modes de torsion (frappe décentrée) | maillet plastique dur | châssis | barre creusée (1 : 4, marimba) … bombée |
| **Célesta** | plaques d'acier minces (5 mm) | marteau de feutre gradué (p = 2,5) | une boîte de bois accordée sous chaque plaque, étouffoirs, mécanique | idem barres |
| **Boîte à musique** | dents de peigne en console, lestées de plomb dans le grave (f2/f1 de 6,2 à 13) ; dents jumelles désaccordées | ergot d'acier : la dent part de sa déflexion statique et glisse en 30 µs | boîte en bois (10 modes) qui porte le son, régulateur, « bourdonnement » de l'étouffoir quand une dent vibrante est repincée | moins … plus de plomb |
| **Kalimba** | lames d'acier à ressort : f2/f1 réglable de 5,26 à 6,49 (mesures de Chapman : 5,3 .. 6,8), 6,0 par défaut | pouce (pulpe + ongle) qui roule hors de la lame | table d'harmonie, boîte de Helmholtz (240 Hz), capsules qui grésillent | bout aminci … long talon derrière le chevalet |
| **Handpan** | champs elliptiques accordés 1 : 2 : 3 + modes non accordés ; le fondamental nourrit l'octave (non-linéarité quadratique de coque mince, résonance interne 1:2) | doigt (pulpe sur os, contact ~3,6 ms) | coque, cavité du « Gu » (85 Hz), autres champs en sympathie, sourdine de la main | — |
| **Tambour à langues** | langues découpées dans une cuve : poutre-plaque conique à encastrement élastique (f2/f1 5,8), torsion (3,9) | maillet caoutchouc | cuve, cavité (115 Hz), langues voisines | langue plus large … plus pointue |
| **Gendèr** | lames de bronze bombées (1 : 2,62 : 5,05 ; gangsa mesuré 2,7 : 4,63), torsion ; **ombak** : paire de lames à 5,5 Hz d'écart, battement constant sur toute l'étendue | panggul (disque de bois rembourré) | tubes de bambou fermés (f, 3f) qui chargent la lame, main qui étouffe | creusée … très bombée |
| **Crotales** | disques de bronze B20 serrés au centre : (3,0)/(2,0) = 2,0 ; (4,0)/(2,0) = 3,5 (Deutsch et al. 2004), modes (n,0) supérieurs par loi de Chladni ; doublets séparés | maillet de laiton | — | — |
| **Verres** | coupes à vin : modes (n,0) de Rayleigh aplatis, eau ajoutée (masse dépendant de n : le (2,0) descend plus que le (3,0)) ; doublets | baguette de bois légère | — | coupe vide … pleine aux trois quarts |

### Mélanges (« Modèle B », « Mélange », « Type »)

* **Parallèle** : les deux objets sont sous le même point de contact. Le maillet ressent la somme des deux admittances
  (poids √(1-β) et √β, réciproques) : la durée du contact et l'énergie transmise changent (ex. baguette de bois :
  piano jouet 375 µs, glockenspiel 188 µs, mélange 281 µs) et chaque objet sonne avec ses propres modes.
* **Morphose** : un seul objet dont chaque mode est interpolé entre ceux de A et de B (fréquences et masses
  géométriquement, formes et pertes linéairement) ; avec l'excitateur « Auto », le maillet se transforme aussi.
* « Auto » choisit le partenaire naturel : piano jouet ↔ glockenspiel, kalimba ↔ boîte à musique, handpan ↔ tambour à
  langues, gendèr → crotales…

---

## 3. Numérique

### Objet modal
Chaque mode : M_i (q̈ + 2σ_i q̇ + ω_i² q) = φ_i F. Récurrence exacte (invariance impulsionnelle) écrite comme le schéma
centré équivalent, sous la forme bien conditionnée p⁺ = r² p + A q + b F, q⁺ = q + p⁺ (A = -(1-r)² - 4r sin²(ωk/2)) :
la fréquence est exacte en simple précision même pour un grave à 192 kHz. Modes par groupes de 8 (vectorisation),
sorties accumulées par voies puis réduites une fois par bloc.

### Contact (frappe, pincement, butée)
F = V'(η) + λ K η^p η̇ avec V = K η^(p+1)/(p+1) (Hertz p = 3/2 ; feutre et laine p = 2,5 .. 2,8) et η = y - u
(maillet - objet au point de contact). Quadratisation de l'énergie (Ducceschi, Bilbao, Willemsen, Serafin 2021) :
ψ = √(2V), g = dψ/dη pris à l'instant n, ψ^{n+½} = ψ^{n-½} + g/2 (η^{n+1} - η^{n-1}). La force est alors linéaire en
l'inconnue : F = (g ψ + Z (η_libre - η^{n-1})) / (1 + Z A), Z = g²/4 + λKη^p/2k ≥ 0, A = k²/m + Σ b_i φ_i > 0. Pas
d'itération ; l'énergie discrète ne peut que décroître par le contact (ψ est tronqué à 0, jamais d'adhérence).
Pinceurs (pouce, ergot) : mouvement imposé, la lame part de la déflexion statique exacte du système discret
(q = bF/(-A)), puis la prise s'annule en cosinus surélevé sur le temps de glissement. Butée unilatérale :
l'étouffoir de la boîte à musique. Après le rebond, le poignet retire le maillet (400 m/s² après 1 ms : les re-contacts
de la première milliseconde sont de vrais doubles coups).

### Pertes
σ(f) = m·(σ_support + η π f) + √m·h (f/5 kHz)², ancrées sur un T60 du fondamental par modèle (limité à 20 s),
m = 4^(1-2·Résonance). Étouffoirs et mains : amortisseurs ponctuels dont la résistance est déduite du taux visé sur
le fondamental (R = 2σM/φ²), les autres modes suivant leur forme au point d'appui (approximation du premier ordre).

### Parties partagées
* caisse / coque : 5 à 10 modes excités par les forces aux supports (réaction d'encastrement ω² ρAL ∫φ, cordons aux
  nœuds), filtrées par le montage ;
* cavité de Helmholtz : excitée par la vitesse volumique des champs / langues ou par la table (kalimba) ;
* capsules : masse posée sur la caisse, contact unilatéral (même loi quadratisée), gravité + fil qui la retient ;
  elles décollent quand l'accélération de la caisse dépasse g_eff (Grésillement) : seuil physique ;
* objets sympathiques : jusqu'à 12 objets × 3 modes accordés sur l'accord et la gamme en cours ;
* tubes et boîtes sous chaque lame (gendèr, célesta), accordés sur le fondamental, qui chargent la lame (amortissement
  de rayonnement).

---

## 4. Mesures (`tests/engines/test_lames.cpp`, tables CSV et figures dans ce dossier)

| Mesure | Résultat |
|---|---|
| Tables modales (`lames_modes.py`) | éléments finis de Timoshenko vérifiés : libre-libre 1 : 2,7565 : 5,4037 : 8,9324 (théorie 2,7565 : 5,4039 : 8,9330), console 1 : 6,2665 : 17,546 (6,2669 : 17,548), masse modale 0,2500 (0,25), participation 0,3915 (0,3915), masse en bout µ = 1 : Ω1 = 1,5573 (Laura 1974 : 1,5573) — `modes_*.csv`, `modes_barres.png`, `modes_lames_pincees.png`, `formes_modales.png` |
| Contact seul (choc de Hertz de deux masses) | durée à ±1,5 échantillon de la théorie (0,3 % pour un contact de 1,1 ms, 3,3 % pour 160 µs à 96 kHz) ; restitution 1,000 ; bilan d'énergie du contact ≤ 0 — `hertz.csv`, `hertz.png` |
| Durées de contact (C6, vélocité 0,8, Dureté 0,5) | laiton 0,063 ms, plastique 0,17, bois 0,19, caoutchouc 1,3, feutre 1,3, laine 3,3 ; doigt sur handpan 3,6 ms ; elles raccourcissent avec la dureté et la vitesse (p > 1) — `contact.csv`, `contact.png` |
| Justesse (3 notes × 3 hauteurs fractionnaires par modèle) | hauteur perçue (sommation sous-harmonique + centroïde des doublets) à ≤ 1,1 cent partout, ≤ 0,33 cent hors piano jouet (doublet de polarisations) — `justesse.csv`, `justesse.png` |
| Rapports de modes | voir §2 ; `ratios.csv` |
| Niveaux | une note à vélocité 0,8 : -15,0 dBFS sur toute l'étendue de chaque modèle ; accord de 4 notes frappées ensemble : -4,2 à -9,7 dBFS — `niveaux.csv` |
| Décroissance | T60 mesuré (Schroeder) = loi à ±2 % (verres -13 %, crotales -5 % : doublets) ; Résonance 0 / 1 = ÷4 / ×4 — `decroissance.csv`, `decroissance.png` |
| Énergie | décroissance libre : jamais de hausse ; le contact ne crée jamais d'énergie — `energie.csv` |
| Ombak | battement mesuré 5,50 Hz sur les trois registres (réglage 5,5 Hz) — `ombak.csv` |
| Grésillement (kalimba) | 0 choc à Grésillement 0 ; à 0,5 : 30 chocs à vélocité 0,15, ~310 à 0,5 : le seuil d'accélération — `buzz.csv` |
| Couplage du handpan | octave / fondamental de -5,5 → -7 dB sans couplage (la frappe à 0,02 s → 1,2 s), de -2,7 → +0,2 dB avec : l'octave s'épanouit après la frappe — `nonlineaire.csv`, `phenomenes.png` |
| Étouffoirs | T60 après relâchement : célesta 2,64 → 0,23 s, gendèr 7,1 → 0,27 s, handpan 6,2 → 0,27 s ; pression 0,9 : -60 dB en 0,9 s |
| Clics | queue d'une voix volée et rampe d'étouffoir : indice de clic 0 dB (la même queue coupée net : 30 à 100 dB) |
| Spectres | une note par modèle — `spectres.csv`, `spectres.png` |
| Robustesse | 200 combinaisons aléatoires de réglages, notes, expressions, gestes, à 44,1 / 48 / 96 / 192 kHz : sorties finies, silence atteint ; valgrind : 0 erreur |
| CPU (48 kHz hôte, 8 voix qui résonnent, 2× en Haute) | natif 0,23–0,57 % d'un cœur par voix (mélange parallèle gendèr × crotales 0,88 %, Éco 0,25 %) ; WebAssembly (node) 0,23–0,59 % par voix, 0,17–0,30 % en Éco — `cpu.csv`, `cpu_wasm.csv`, `cpu.png` |

Les figures sont redessinées par `python3 tests/engines/plot_lames.py` à partir des CSV.

### Reproduire
```bash
python3 tests/engines/lames_modes.py          # tables modales (numpy, scipy) -> core/src/engines/lames/LamesTables.cpp
g++ -std=c++17 -O2 -Wall -Wextra -I. -Icore/src tests/engines/test_lames.cpp core/src/engines/Lames.cpp \
    core/src/engines/lames/*.cpp -o /tmp/test_lames && /tmp/test_lames     # depuis la racine du dépôt
/tmp/test_lames quick | valgrind | only <test>...   # calib : propose gains et pentes de niveau
python3 tests/engines/plot_lames.py
```
Rendus : `renders/lames_*.wav` (48 kHz) et `renders/lames_mp3/` (démonstrations de chaque modèle, mélanges, et les
scènes « Berceuse mécanique » et « Ombak » sur 60 s).

---

## 5. Sources

* Timoshenko, poutres : S. M. Han, H. Benaroya, T. Wei, « Dynamics of transversely vibrating beams using four
  engineering theories », J. Sound Vib. 225 (1999) ; coefficient de cisaillement : G. R. Cowper, J. Appl. Mech. 33 (1966).
* Console à masse en bout : P. A. A. Laura, J. L. Pombo, E. A. Susemihl, J. Sound Vib. 37 (1974).
* Barres, marimba, résonateurs : N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments* (Springer, 1998) ;
  T. D. Rossing, *Science of Percussion Instruments* (World Scientific, 2000) ; A. Chaigne, V. Doutaut, « Numerical
  simulations of xylophones I », JASA 101 (1997) ; I. Bork, « Practical tuning of xylophone bars and resonators »,
  Applied Acoustics 46 (1995) ; A. Chaigne, J. Kergomard, *Acoustics of Musical Instruments* (Springer, 2016).
* Contact : H. Hertz (1882) ; K. L. Johnson, *Contact Mechanics* (1985) ; K. H. Hunt, F. R. E. Crossley, J. Appl. Mech.
  42 (1975) ; A. Stulov, « Hysteretic model of the grand piano hammer felt », JASA 97 (1995) ; M. Ducceschi,
  S. Bilbao, S. Willemsen, S. Serafin, « Linearly-implicit schemes for collisions in musical acoustics based on energy
  quadratisation », JASA 149 (2021) ; S. Bilbao, *Numerical Sound Synthesis* (Wiley, 2009).
* Kalimba : D. Chapman, « Investigating the sound of an African thumb piano (kalimba) », Canadian Acoustics (2012) :
  f2/f1 5,3 .. 5,9 ; résumé ASA 155e congrès (2008) : 5,9 .. 6,8 sur un kalimba Hugh Tracey ; modèle chevalet appuyé /
  barre encastrée.
* Hang / handpan : T. D. Rossing, U. J. Hansen, F. Rohner, S. Schärer, « Acoustics of the Hang », ISMA 2007 ;
  A. Morrison, T. D. Rossing, « The extraordinary sound of the hang », Physics Today 62(3) (2009) : trois partiels
  1 : 2 : 3, Ding couplé à la résonance de Helmholtz, Gu = col du résonateur ; pic de cavité vers 85 Hz (résumé ASA,
  155e congrès, 2008).
* Crotales : B. M. Deutsch, C. L. Ramirez, T. R. Moore, « The dynamics and tuning of orchestral crotales », JASA 116 (2004).
* Verres : A. P. French, « In vino veritas: a study of wineglass acoustics », Am. J. Phys. 51 (1983) ; T. D. Rossing,
  « Acoustics of the glass harmonica », JASA 95 (1994).
* Gamelan : mesures de métallophones balinais de l'université Brigham Young (K. Gee et coll. : mêmes formes modales
  que la barre libre, rapports plus bas et plus variables ; gangsa 1 : 2,7 : 4,63) ; ombak : C. McPhee, *Music in Bali*
  (1966), M. Tenzer, *Gamelan Gong Kebyar* (2000) — battements de quelques hertz, constants sur l'étendue.
* Piano jouet : brevets Schoenhut (tiges d'acier fixées à une extrémité, marteaux sur bras pivotants).

Aucun code tiers n'est repris : tout est écrit à partir de ces publications.

---

## 6. Limites

* Tables modales calculées pour un coefficient de Poisson d'acier (ν = 0,29) pour toutes les barres (bronze : écart
  négligeable sur les rapports) ; les modes au-delà du 8e utilisent les formes d'Euler-Bernoulli.
* Champs du handpan, crotales et verres : modèles analytiques recalés sur les mesures publiées, pas d'éléments finis
  de coque ; le couplage entre champs passe par la banque sympathique, pas par une coque modale complète.
* Résonateurs d'air couplés dans un seul sens (la charge de rayonnement sur la lame est un amortissement ajouté).
* Étouffoirs : amortissement modal du premier ordre (pas de couplage entre modes) ; seul l'étouffoir de la boîte à
  musique est un vrai contact.
* L'étalonnage de niveau corrige une parabole en octaves par modèle : au-delà de l'étendue mesurée, les niveaux suivent
  la physique, sans garantie de -15 dBFS.
* Les objets très graves pour leur modèle (glockenspiel à C3…) restent physiques mais extrapolent les tables (élancement
  borné à 0,005–0,11).
