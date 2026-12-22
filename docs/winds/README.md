# Winds — instruments à vent en modèles physiques

Emplacement n° 2 des moteurs de Pénombre (`kId = "winds"`, `core/src/engines/winds/`). Seize instruments à vent,
chacun joué par un **musicien simulé** (souffle, langue, embouchure, vibrato, oreille) : flûtes (concert, alto,
basse), flûte à bec, flûte de Pan, shakuhachi, bansuri, ocarina, clarinette et clarinette basse, hautbois, cor
anglais, basson, harmonium, accordéon, orgue à tuyaux. Quatre mécanismes physiques, tous en guides d'ondes ou en
équations différentielles discrétisées, accordés exactement à chaque note. Le moteur a été écrit à neuf.

| Fichier | Rôle |
|---|---|
| `WindsDsp.h` | ligne à retard (lecture de Lagrange), **perce** en guide d'ondes avec évent de registre, conception des filtres de pertes, réponses complexes pour l'accord exact |
| `WindsModels.h/.cpp` | données des instruments (tessitures, registres, perce, anche, jet, caractère) |
| `Winds.h/.cpp` | le moteur : voix, musicien, anche, jet, ocarina, anches libres, orgue, vent partagé, oreille, étalonnage |
| `WindsPresets.cpp` | 16 presets |
| `tests/engines/winds/` | tests et mesures (`test_winds.cpp`, `WindsRig.h`), banc WebAssembly (`bench_winds.cpp`), MP3 (`make_mp3.sh`) |

## Instruments

| Modèle | Mécanisme | Tessiture (MIDI) | Registres (mode de la colonne qui sonne) |
|---|---|---|---|
| Flute / Alto Flute / Bass Flute | jet + perce cylindrique ouverte | 60–96 / 55–91 / 48–84 | 1 (fondamental), 2 (octave), 3 (douzième) |
| Recorder (alto) | jet (conduit fixe) + perce | 65–91 | 1, 2, 3 |
| Pan Flute | jet + tuyau **bouché** (harmoniques impairs) | 55–91 | 1 |
| Shakuhachi / Bansuri | jet + perce ouverte (bambou) | 62–88 / 55–88 | 1, 2, 3 |
| Ocarina | jet + **résonateur de Helmholtz** | 60–93 | — |
| Clarinet / Bass Clarinet | anche simple + perce **cylindrique** | 50–91 / 34–74 | 1 (chalumeau), 2 (douzième, clé de registre) |
| Oboe / English Horn / Bassoon | anche double + perce **conique** | 58–84 / 52–79 / 43–67 | 1, 2 (octave, clé d'octave) |
| Harmonium | anches libres (cellules), jeux 16'–2' | 29–96 | — |
| Accordion | anches libres (sommier), jeux L / M / M− / M+ / H | 41–96 | — |
| Pipe Organ | tuyaux à bouche (jet + tuyau), 6 jeux, vent partagé | 36–96 | — |

Hors tessiture, l'instrument est prolongé d'une octave de chaque côté (anches : pas au-dessus de leur aigu), puis
les notes se replient par octaves.

## Physique

### La perce (guide d'ondes, `Bore`)

Ondes de pression aller et retour (Smith 1986). Sans évent, une seule ligne porte l'aller-retour ; avec un **évent de
registre** à `l1` échantillons de l'excitation, trois lignes (excitation → évent, évent → excitation, évent → pavillon
→ évent). L'extrémité est un filtre : pertes visco-thermiques et de rayonnement (Fletcher & Rossing : α ≈ 3·10⁻⁵ √f / a
par mètre ; rayonnement d'un bout non bafflé |R| ≈ exp(−(ka)²/2)) ramenées à un passe-bas d'ordre 1 ajusté en deux
fréquences, puis la **fréquence de coupure du réseau de trous** de Benade (2ᵉ ordre ; clarinette 1,5 kHz, hautbois
0,9 kHz, cor anglais 0,75 kHz, basson 0,45 kHz, flûte 2,1 kHz…) : au-dessus, les ondes fuient par les trous ouverts,
le spectre rayonné suit l'excitation, la résonance n'agit plus. Le son est la dérivée de l'onde qui arrive au bout
ouvert (rayonnement d'un monopôle ∝ dU/dt) ; pour un tuyau bouché, celle du débit à la bouche.

**Évent de registre.** Un petit trou latéral (inertance μ, résistance R : jonction parallèle de deux guides, intégrée
par la règle des trapèzes) placé au **nœud de pression du mode voulu** le plus proche de l'excitation : il n'agit pas
sur ce mode et amortit le fondamental de la colonne (Benade). Mesuré : un trou de μ fixe déplace le premier mode sans
l'éteindre (le pic d'impédance reste le plus haut) ; il faut un trou **résistif** (cheminée étroite) et une inertance à
l'échelle de la colonne (ω·μ = 0,5 à son fondamental) pour que le registre tienne sur toute la tessiture sans
sous-harmonique.

**Accord exact.** À chaque note, le retard de la ligne est résolu pour que la boucle satisfasse la condition de phase
**à la fréquence jouée** : maximum d'impédance pour une anche (arg R = 2 atan β, β : susceptance des éléments localisés
à l'anche), minimum pour une embouchure de flûte (R = −1), en comptant la phase des filtres, de l'évent et des éléments
localisés (méthode de Newton sur la réponse complexe de la boucle). Pour les petites variations (vibrato, bend, oreille)
le retard suit D(ω) = (ω₀D₀ + φ'·(ω − ω₀))/ω. Lecture fractionnaire de Lagrange d'ordre 3.

### Anche simple et anche double

Modèle de McIntyre, Schumacher & Woodhouse (1983) sous la forme normalisée de Guillemain, Kergomard & Voinier (2005) :
anche = oscillateur (fréquence f_r, amortissement q_r — les lèvres) piloté par la différence de pression ; débit de
Bernoulli à travers l'ouverture W = 1 + y : u = ζ W sgn(Δp) √|Δp| (γ = p_bouche / p_fermeture). Le déplacement de
l'anche est explicite (différences centrées), le débit et la pression à l'anche se résolvent alors **exactement** (une
équation du second degré en √|x|) à chaque échantillon. **Anche battante** : W ≤ 0 ferme le débit. **Anche double** :
pertes de charge dans le canal (Vergez, Almeida, Caussé & Rodet 2003), u = ζW√|Δp| / √(1 + ψW²). Mesuré : sans ψ, les
notes graves du hautbois partent sur les modes 2 ou 3 de la perce ; avec ψ = 1 le fondamental parle — c'est la
conclusion de l'article.

**Perce conique, jonction sphérique.** Pour une onde sphérique, l'admittance d'onde est Y = Y_c (1 + 1/(jkx)) :
l'**inertance** M = ρx₀/S₀ du sommet manquant se met en parallèle de la perce à l'anche (ce que j'ai vérifié : la
fréquence de résonance d'un tronc de cône ainsi terminé vaut celle du cône complet, tan(kL) = −kx₀). Le **volume de
l'anche** (compliance C) s'y ajoute ; avec V = S₀x₀/3 (le volume du sommet manquant, règle de Benade) les résonances
calculées sont harmoniques à 0,01 près (2,00 / 3,00 / 4,01 × f₁), et s'étirent sans lui (2,01 / 3,04 / 4,09). Les deux
éléments sont intégrés par la règle des trapèzes dans la même résolution exacte. Clarinette : volume du bec seul.

**Langue.** Une force ferme l'anche avant que le souffle n'arrive ; la pression monte derrière la langue (≈ 85 % de la
cible), puis la langue quitte l'anche en 3 à 13 ms selon « Tongue ». **Registres** : clé de douzième (clarinettes),
clé d'octave (anches doubles). **Embouchure** : le musicien serre les lèvres dans l'aigu (fréquence de l'anche +0,6
octave sur le dernier tiers de la tessiture), ouvre davantage l'anche dans la nuance forte et la ferme un peu dans la
nuance piano (sinon la dynamique d'une anche battante sature : 0,2 à 0,6 dB seulement entre pp et ff, mesuré).

### Jet (flûtes, flûte à bec, Pan, shakuhachi, bansuri, tuyaux d'orgue)

Modèle de jet (Verge 1997 ; Fabre, Hirschberg & Wijnands 1996 ; de la Cuadra 2005) : la vitesse acoustique à la
bouche dévie le jet à la sortie du conduit (lèvres) ; la perturbation est convectée jusqu'au biseau en un temps
τ = W/(0,4 U_j) (« Jet delay », ici une fraction ξ de la période) et amplifiée ; le jet se partage de part et d'autre
du biseau selon un profil de Bickley (tanh) décalé de y₀ (« Edge » : harmoniques pairs) ; la source est **dipolaire**,
proportionnelle à la dérivée du débit qui entre dans le tuyau, Δp ∝ −d/dt[U_j(1 + tanh((η − y₀)/b))]. L'établissement
du débit moyen du jet donne l'impulsion de l'attaque (étalée sur le temps de formation du jet). **Pertes
tourbillonnaires** au biseau (∝ v|v|, Fabre et al. 1996), forme saturante (jamais de surcorrection) : sans elles le jet
sature en créneau (spectre impair de clarinette) ; avec elles le spectre décroît comme celui d'une flûte (do4 : h2 ≈ h1,
puis −3, −5, −9, −16 dB). **Turbulence** dans le jet (bruit qui déplace le jet sur le biseau : il est modulé par
l'oscillation) et souffle direct, d'un niveau qui suit la note (le son rayonné croît avec la fréquence, le bruit non).
**Ouverture des lèvres** : le débit du jet suit la nuance (le seul souffle laisse l'amplitude presque constante : 3 dB,
mesuré). Le **gain de boucle** est normalisé à chaque note (même marge partout, ≈ 7) : toutes les notes parlent de la
même façon.

Le musicien garde le jet près de son optimum quand il souffle plus fort (lèvres qui suivent : 35 % de la variation de
vitesse du jet subsiste) ; **Overblow** pousse le jet au-delà : la flûte passe à l'octave, à la douzième, à la double
octave (bascule physique, avec hystérésis), et l'oreille accorde l'harmonique obtenue sur la série. **Shakuhachi** :
attaque *muraiki* (Chiff : bouffée de turbulence), *nayashi* (Bend in : la note part basse et monte), *meri / kari*
(bend MPE : la colonne s'allonge ou se raccourcit — l'ombre des lèvres sur l'utaguchi), *yuri* (vibrato de hauteur
lent, irrégulier). Flûte de Pan : tuyaux bouchés (harmoniques pairs à −40 / −50 dB).

### Ocarina (résonateur de Helmholtz)

Le même jet excite une seule résonance (passe-bande, Q ≈ 40) : son presque pur (harmoniques −30 dB), souffle.

### Anches libres (harmonium, accordéon)

La lame est un oscillateur (raideur pré-gauchie : sa fréquence propre est exacte dans le schéma d'Euler symplectique)
qui traverse sa fente. Mon modèle « minimal » d'après Millot & Baumann (2007) — lame, débit à travers la fente,
cellule en amont — n'oscillait pas : l'analyse linéaire montre que, sans couplage acoustique, le côté amont de la fente
amortit toujours et que seul le côté aval entraîne. J'ai donc écrit le couplage sous sa forme réduite de seuil
(Ricot, Caussé & Misdariis 2005 ; Millot & Baumann 2007) : un **amortissement aérodynamique négatif proportionnel à
la pression** dans la cellule, actif tant que la lame couvre la fente, limité par la traînée de l'air (∝ V|V|) ; le
**débit** suit la géométrie (ouverture de chaque côté de la plaque, bords arrondis), la **cellule** est nourrie par le
vent (intégration implicite). Le son est la dérivée du débit filtrée par la **chambre** (cellule d'harmonium, sommier
et cassotto d'accordéon). Lame posée au-dessus de la plaque : le fondamental et le 2ᵉ harmonique sont proches (h2 ≈
+5 dB), spectre riche qui décroît. Hauteur : celle de la lame, qui baisse légèrement quand la pression baisse (−2 à
−4 cents en pp, mesuré).

**Jeux** : 16', 8', 8' II, 8' céleste, 4', 2'. Harmonium : bourdon, diapason, dulciana (lame plus douce), voix céleste
(accordée de « Detune »), principal, piccolo. Accordéon : L, M, M− et M+ (musette : M−/M+ à ∓Detune), H. Chaque lame a
sa propre erreur d'accord (Wear) ; les lames de tiré et de poussé de l'accordéon sont deux jeux différents.

### Orgue

Chaque tuyau est un jet + tuyau. Jeux : **Bourdon 16'** (bouché), **Principal 8'**, **Gedackt 8'** (bouché),
**Salicional 8'** (étroit, céleste : accordé de « Detune »), **Octave 4'**, **Doublette 2'**. Diamètres d'après
l'échelle de Töpfer (le diamètre se divise par deux toutes les ~16,5 notes) : les pertes de rayonnement des tuyaux
larges éteignent les harmoniques (bourdons), les tuyaux étroits sont riches (gambes). Chaque tuyau est **harmonisé**
(rapport ξ = 0,6 où le jet ne tire presque pas la hauteur, puis une table d'accord) ; les tuyaux de la moitié de
gauche et de droite du sommier (ut / ut♯) sont placés de part et d'autre. Les gros tuyaux parlent lentement (8' grave :
≈ 330 ms ; aigu : 20–70 ms). Les plus petits tuyaux ouverts (au-dessus de sol♯6) reprennent à l'octave inférieure
(reprise), les bourdons gardent tout le clavier.

### Le vent partagé

Orgue, harmonium et accordéon partagent **un** vent : réservoir et porte-vent en oscillateur amorti autour de la
pression réglée, qui **s'affaisse quand beaucoup de tuyaux ou de lames parlent** (la demande de chaque tuyau dépend de sa
taille) et oscille en revenant (« Wind » : stable → vent souple qui respire). Les tuyaux suivent la pression du sommier
(hauteur et timbre). Mesuré : un accord de 7 notes × 3 jeux fait baisser la pression de 1,3 % (Wind 0) à 14 % (Wind
95 %) et baisser une note tenue de 0,3 à 7,2 cents. **Tremblant** d'orgue (« Tremolo » : modulation de la pression),
**pédales** de l'harmonium (respiration à ≈ 0,55 Hz) et **ventilateur vox humana**, **soufflet** de l'accordéon : sa
course avance avec le débit ; au bout, le musicien le retourne (creux de pression de 140 ms, l'autre jeu de lames), et
le **bellows shake** (Tremolo).

### Le musicien

* **Souffle** : enveloppe à deux pôles (Attack, Release), pression selon Pressure + vélocité (Velocity), fluctuation
  lente (`Drift`, ≈ 1/f), pression MPE.
* **Vibrato** : arrive tard (Vib delay), s'installe en 0,6 s, vitesse et ampleur qui errent (Wander, `Drift`) ; de
  souffle pour les flûtes, hautbois, basson, Pan (modulation de pression : amplitude, timbre et un peu de hauteur à
  travers la physique) ; de hauteur pour le shakuhachi (yuri) et le bansuri ; pas pour la clarinette (idiome).
* **L'oreille** : la période du fondamental (passe-bande, passages par zéro interpolés) comparée à la hauteur voulue
  corrige lentement la longueur de la colonne (0,1 s pendant l'attaque puis 0,3 s, ±7 %) : le tirage non linéaire de
  l'anche ou du jet (−10 à −37 cents pour la clarinette, ±25 cents pour un jet selon la pression) disparaît, le vibrato
  reste. Orgue et anches libres n'ont pas d'oreille : ils sont accordés par table (le facteur d'orgue, l'accordeur).
* **Legato** (Mode) : sur le même registre les doigts changent et le souffle continue (glissé de Glide) ; à travers un
  registre, une nouvelle voix prend le relais sans coup de langue.

## Organique

| Couche `Organic` | Sens dans Winds |
|---|---|
| `note().velocity`, `hardness` | pression de souffle, vitesse de la langue ; anche : raideur ; orgue : ouverture de la soupape |
| `note().brightness` | embouchure : ouverture des lèvres (jets), ouverture de l'anche ζ ; lame : sa position ; orgue : décalage du jet |
| `note().position` | place des lèvres sur le biseau (y₀) et temps de jet |
| `note().pitchCents` | l'erreur d'intonation du musicien : la hauteur que l'oreille vise, réalisée par la longueur de colonne |
| `note().delay`, `noise`, `decay` | retard d'attaque, souffle, durée du relâchement |
| `keyCents`, `keyBrightness`, `keyGauss` | voicing des trous (coupure du réseau), accord et décalage de chaque tuyau, de chaque lame |
| `Drift` | souffle, vibrato qui erre, soufflerie de l'orgue |
| `memory()` | anche « chaude » (un peu plus amortie) ; note répétée attaquée plus directement (moins de nayashi) |

Life 0 : notes identiques (bruits reproduits à l'identique). Life 50 % : 8 notes identiques donnent 8 notes différentes
(mesures plus bas).

## Commandes

Première couche (`addLayer`) : **Model**, **Breath** (pression + vélocité), **Tone** (embouchure + trous + biseau),
**Air** (souffle + chiff), **Expression** (vibrato, délai, errance, bend in), **Articulation** (langue, attaque,
chiff), **Length** (relâchement, attaque), **Wind** (vent, detune, tremolo, largeur).

Sections : *Instrument* (Model, Mode, Voices, Glide) ; *Breath* (Pressure, Velocity, Air, Attack, Release, Tongue,
Overblow) ; *Embouchure* (Embouchure, Edge, Holes, Chiff, Bend in) ; *Vibrato* (Vibrato, Vib rate, Vib delay,
Wander) ; *Ranks* (16', 8', 8' II, 8' Celeste, 4', 2', Detune) ; *Wind* (Wind, Tremolo, Trem rate) ; *Output* (Width,
Level) ; *Organic* (Life, Wear).

**MPE** : pression → souffle (pression et ouverture des lèvres), timbre → embouchure (ζ de l'anche, couverture du
jet), bend → hauteur à travers la colonne (meri / kari du shakuhachi), sur l'orgue et les anches libres par la
raideur des lames et la boucle des tuyaux.

**Qualité** : Éco = taux de l'hôte ; Haute (et Ultra) = ×2 pour les colonnes solistes (anche battante, saturation du
jet et dérivée de la source large bande ; résolution d'accord des colonnes courtes) ; lames et tuyaux d'orgue restent
calculés à ≤ 48 kHz (interpolés).

## Presets

| # | Nom | Catégorie | Effets de voix |
|---|---|---|---|
| 1 | Night Flute | Flute | Hall 4,5 s, pré-délai 30 ms |
| 2 | Alto Lullaby | Flute | Swell (la queue fleurit derrière chaque note) + Wood Room |
| 3 | Bass Flute Murmur | Flute | Dimension + Cloud 7 s |
| 4 | Bamboo Breath | Breath | shakuhachi muraiki / nayashi / yuri, Hall 5,5 s, pré-délai 55 ms |
| 5 | Bansuri Dawn | Breath | Chamber |
| 6 | Pan Pipes in Fog | Breath | Dimension lente + Cloud |
| 7 | Ocarina Clay | Breath | Halo (résonances sympathiques de l'accord) + Wood Room |
| 8 | Clarinet Low Voice | Reed | Tape léger + Chamber |
| 9 | Bass Clarinet Shadow | Bass | Hall |
| 10 | Oboe Elegy | Reed | Hall |
| 11 | Cor Anglais Distance | Reed | Cloud 7,5 s très loin |
| 12 | Harmonium Hymn | Reed Organ | 8' + céleste + 16', Chamber |
| 13 | Reed Organ Dust | Reed Organ | vieil harmonium (Wear 70 %), Dust + petite Wood Room |
| 14 | Musette Evening | Reed Organ | musette M−/M/M+, soufflet qui se retourne, Wood Room |
| 15 | Chapel Organ | Organ | Principal + Gedackt, Hall 6 s |
| 16 | Celeste Pipes | Organ | Salicional céleste + Gedackt, tremblant, Cloud 8 s |

Niveaux réglés sur la phrase d'audition (`penombre_audition winds`) : crête −3,2 à −7,8 dBFS, efficace −19 à
−27 dBFS (tableau plus bas).

## Mesures

Tout est produit par `build/tools/penombre_test_winds` (tableaux `docs/winds/*.csv`). Hôte 48 kHz, qualité Haute,
blocs de 32 échantillons, sortie décimée comme dans l'application. « Mesuré » = mesuré sur le modèle ; « publié » =
valeur de la littérature utilisée comme donnée ; « estimé » = réglage de ma part, sans mesure de référence.

### Chaque note parle (`survey.csv`)

Toutes les notes de chaque tessiture (pas de 3,5 demi-tons, hauteurs fractionnaires lo + 0,37 + 3,5 k) aux vélocités
0,25 / 0,6 / 0,8 / 1, Life 0 : une note « parle » si son fondamental est bien là (amplitude ≥ 0,12 × l'efficace), à
moins de 60 cents de la cible, sans sous-harmonique (f/2, f/3 < −18 dB) et à plus de −55 dBFS efficace.

| Modèle | notes × vél. | parlent | justesse max (ct) | crête à v 0,8 (dBFS) | attaque à v 0,8 (ms, médiane / max) | pp → ff (dB efficace) |
|---|---|---|---|---|---|---|
| Flute | 44 | 44 | 0,41 | -16,6 … -12,3 | 88 / 132 | 9,0 |
| Alto Flute | 44 | 44 | 0,29 | -17,9 … -12,3 | 133 / 207 | 8,9 |
| Bass Flute | 44 | 44 | 0,42 | -17,9 … -11,8 | 183 / 249 | 8,8 |
| Clarinet | 48 | 48 | 0,28 | -15,7 … -13,9 | 66 / 105 | 15,1 |
| Bass Clarinet | 48 | 48 | 0,20 | -16,8 … -14,4 | 92 / 155 | 14,9 |
| Oboe | 32 | 32 | 0,34 | -15,6 … -14,9 | 47 / 68 | 11,8 |
| English Horn | 32 | 32 | 0,39 | -15,9 … -14,9 | 49 / 86 | 11,7 |
| Bassoon | 28 | 28 | 2,45 | -16,9 … -15,3 | 90 / 186 | 11,6 |
| Recorder | 32 | 32 | 0,50 | -18,3 … -12,6 | 54 / 117 | 9,3 |
| Pan Flute | 44 | 44 | 0,48 | -18,3 … -15,5 | 68 / 121 | 8,1 |
| Shakuhachi | 32 | 32 | 0,23 | -19,4 … -15,8 | 84 / 144 | 9,1 |
| Bansuri | 40 | 40 | 0,27 | -18,8 … -13,4 | 135 / 207 | 8,9 |
| Ocarina | 40 | 40 | 0,21 | -16,0 … -15,1 | 84 / 167 | 10,4 |
| Harmonium | 80 | 80 | 3,53 | -16,5 … -15,1 | 128 / 217 | 2,0 |
| Accordion | 64 | 64 | 2,33 | -15,4 … -14,9 | 118 / 177 | 2,2 |
| Pipe Organ | 72 | 72 | 1,25 | -16,6 … -13,0 | 70 / 356 | 0,0 |

Les flûtes et le shakuhachi parlent plus lentement dans le grave (attaque de 90 à 250 ms à mf, publiée : quelques
dizaines à ~150 ms pour une attaque détachée), l'orgue de 20 ms (aigu) à ≈ 350 ms (8' grave) : les gros tuyaux parlent
lentement. L'harmonium et l'accordéon varient peu avec la vélocité (le soufflet fait la nuance), l'orgue pas du tout.
Leur hauteur bouge un peu avec la pression (−2 à −4 cents en pp : anches libres, mesuré).

### Justesse (`pitch.csv`)

Régime établi (1,2–1,9 s), notes fractionnaires (lo + 0,37 + 4,5 k), Life 0, erreur de touche délibérée retirée :
**pire écart 1,68 cent** (harmonium, qui garde ses petites erreurs de lame), moyenne 0,16 cent sur 139 notes ; flûtes,
anches, Pan, shakuhachi, bansuri, ocarina ≤ 0,2 cent (l'oreille) ; accordéon 0,99 ; orgue 0,91. Le tirage brut (sans
oreille ni table) : clarinette −10 à −37 cents selon la hauteur, hautbois −3 à −9, flûtes +2 à +25 selon la pression,
tuyaux d'orgue +1 à +26 (aigu), lames −2 à +10.

### Spectres (`spectra.csv`)

Harmoniques rayonnés (dB par rapport au fondamental), Life 0, réglages par défaut, mf/f :

| Instrument, note | h2 | h3 | h4 | h5 | h6 | centroïde | bruit / harmoniques | attaque |
|---|---|---|---|---|---|---|---|---|
| Flûte ré4, f | +2,8 | −2,5 | −5,6 | −8,5 | −15,6 | 660 Hz | −23,6 dB | 117 ms |
| Flûte fa♯5, f | −12,4 | −9,7 | −23,2 | −20,9 | −41,6 | 966 Hz | −23,1 dB | 56 ms |
| Clarinette mi3, f | −24,0 | −0,3 | −18,1 | −1,1 | −15,4 | 827 Hz | −28,9 dB | 60 ms |
| Clarinette si4 (douzième), f | −14,8 | −5,4 | −19,1 | −19,6 | −24,0 | 771 Hz | −28,3 dB | 91 ms |
| Hautbois do4, f | −0,2 | −1,9 | −8,7 | −10,5 | −9,6 | 682 Hz | −22,6 dB | 52 ms |
| Basson la2, f | +1,2 | +0,1 | −2,6 | −10,0 | −11,6 | 641 Hz | −14,8 dB | 89 ms |
| Flûte de Pan la3, f | −42,9 | −6,7 | −39,7 | −20,6 | −41,3 | 314 Hz | −27,1 dB | 96 ms |
| Shakuhachi mi4, f | +3,3 | −2,8 | −6,4 | −8,9 | −17,9 | 781 Hz | −16,7 dB | 126 ms |
| Ocarina ré4, f | −52,4 | −30,8 | −48,6 | −32,3 | −46,3 | 299 Hz | −40,5 dB | 177 ms |
| Harmonium sol1 8', f | +5,2 | −3,2 | −2,0 | −1,8 | −16,3 | 208 Hz | −24,0 dB | 198 ms |
| Accordéon la4 M, f | +6,6 | +1,6 | −14,7 | −9,1 | −9,4 | 1002 Hz | −34,9 dB | 112 ms |
| Orgue, principal 8' ré2 | +0,8 | −8,0 | −10,6 | −15,0 | −12,3 | 142 Hz | −30,7 dB | 332 ms |

Ce qui est conforme à la littérature (qualitativement) : clarinette grave à harmoniques pairs très faibles (−18 à
−24 dB) et impairs forts, registre de douzième plus égal ; hautbois à h2–h3 aussi forts que le fondamental ; basson
riche jusqu'au formant ≈ 500 Hz (coupure du réseau 450 Hz) ; flûte grave à h2 ≈ h1, aigu presque pur ; tuyau bouché
(Pan) sans harmoniques pairs ; ocarina quasi sinusoïdal. Les niveaux exacts des partiels ne sont **pas** ajustés sur
des spectres mesurés d'instruments réels (estimés).

### Organique (`organic.csv`)

Huit notes identiques (vélocité 0,7, 1,8 s, analyse 0,7–1,38 s, sans vibrato) :

| | Life 0 | Life 50 % : centroïde / hauteur | Life 100 % : centroïde / hauteur |
|---|---|---|---|
| Flûte sol4 | identiques | 1,71 % / 0,57 ct | 2,99 % / 1,39 ct |
| Clarinette sol3 | identiques | 1,68 % / 0,57 ct | 3,26 % / 1,10 ct |
| Hautbois fa4 | identiques | 0,91 % / 0,51 ct | 1,82 % / 1,11 ct |
| Shakuhachi mi4 | identiques | 2,16 % / 0,63 ct | 5,35 % / 1,18 ct |
| Flûte de Pan la4 | identiques | 1,93 % / 0,69 ct | 4,10 % / 1,21 ct |
| Harmonium la3 | 0,04 % / 0,04 ct (vent libre) | 1,20 % / 1,23 ct | 2,24 % / 2,43 ct |
| Orgue la3 | identiques | 1,32 % / 1,08 ct | 2,47 % / 2,15 ct |

Life 0 : identiques à l'échantillon près (l'harmonium garde la respiration de ses pédales : spectralement identique).

### Vibrato

Note tenue, Vibrato 60 %, Life 0, fenêtre 1,5–2,9 s (après l'arrivée du vibrato) : variation de hauteur (écart-type /
étendue) et de niveau (étendue, fenêtres de 10 ms) — la pulsation de souffle fait varier le débit, donc l'amplitude et
le timbre, et un peu la hauteur à travers la physique :

| | hauteur | niveau |
|---|---|---|
| Flûte la4 | 5,3 / 15,2 cents | 3,7 dB |
| Hautbois sol4 | 3,0 / 8,7 cents | 3,1 dB |
| Shakuhachi mi4 (yuri, de hauteur) | 14,6 / 41,7 cents | 2,8 dB |
| sans vibrato (flûte) | 0,0 / 0,1 cent | 0,3 dB |

### Vent partagé (`wind.csv`)

Orgue (8' + 8' bouché + 4'), une note la4 tenue, puis un accord de 7 notes (21 tuyaux) :

| Wind | pression minimale | la4 tenu |
|---|---|---|
| 0 % | 0,987 | −0,3 cent |
| 30 % (défaut) | 0,976 | −1,0 cent |
| 60 % | 0,943 | −3,3 cents |
| 95 % | 0,864 | −7,2 cents |

Accordéon, Wind 100 %, accord de 4 notes × 3 lames tenu 12 s : 4 retournements du soufflet.

### Clics, robustesse, temps réel

**Clics** (`clicks.csv` : plus grand saut local de la dérivée seconde, × la médiane de ±60 ms ; une attaque depuis le
silence compte) : vol de voix et répétitions 2,8–33,8 (attaques détachées de flûte et clarinette : 27–34 ; anches
libres et orgue 3–10), sauts brusques de 14 paramètres pendant un accord 2,5–21, changements de modèle 29,5 ; seuil du
test 40. **Fuzz** : 32 rendus (44,1 / 48 / 96 / 192 kHz × Éco / Haute × graines), paramètres, notes (10–120) et
expression aléatoires : toujours fini, crête 0,81. **Aucune allocation** dans `setParams`, `noteOn`, `noteOff`,
`noteExpression`, `process` (opérateur `new` compté sur 4000 blocs, modèles, jeux et mode changés en route).
**Dénormaux** : FTZ/DAZ dans `process`, états des boucles vidés sous 10⁻¹⁸, voix éteintes sous −110 dB.

**Coût**, 8 notes tenues, un cœur, 48 kHz (machine partagée à 4 cœurs : ±1,5 point d'un essai à l'autre) :

| Cas | natif Éco | natif Haute | WebAssembly Éco | WebAssembly Haute |
|---|---|---|---|---|
| 8 notes, flute | 2,2–2,6 % | 3,8–4,3 % | 3,30 % | 6,15 % |
| 8 notes, clarinet | 1,6 % | 2,8–3,1 % | 2,56 % | 5,04 % |
| 8 notes, oboe | 1,8 % | 3,5–4,9 % | 3,23 % | 4,63 % |
| 8 notes, shakuhachi | 2,0 % | 3,5 % | 3,11 % | 6,60 % |
| 8 notes, ocarina | 1,5–2,5 % | 2,6–4,6 % | 2,00 % | 3,41 % |
| 8 notes, harmonium 8' | 1,6–2,2 % | 1,9–3,1 % | 1,94 % | 3,21 % |
| 8 notes, accordion musette (3 reeds) | 2,0–3,5 % | 2,5–4,9 % | 2,86 % | 3,49 % |
| 8 notes, organ 8' (1 rank) | 1,4–2,4 % | 1,6–3,2 % | 2,32 % | 2,91 % |
| 8 notes, organ 16'+8'+8'+4' (4 ranks) | 4,7–8,3 % | 5,5–6,6 % | 8,07 % | 14,44 % |

Natif : deux mesures (temps CPU du processus dans `test_winds only cpu`, temps réel du meilleur de 3 essais dans
`bench_winds`), d'où une plage ; `cpu.csv`, `cpu_native_bench.csv`, `cpu_wasm.csv`.

Tous les instruments à une colonne ou un jeu restent sous 5 % en Haute ; un orgue à 4 jeux (32 tuyaux) coûte 5,5–6,6 %
en natif. WebAssembly (Node 22, `-O3 -msimd128`, `bench_winds.cpp`) : 1,3 à 1,8 × le natif (orgue à 4 jeux en
Haute : ≈ 2,5 ×, 14 %).

## Rendus (`renders/winds_mp3/`, 13 Mo)

* `winds_NN_*.mp3` : chaque preset dans le **moteur complet avec ses effets de voix**, sur la phrase d'audition
  (`penombre_audition winds`).
* Démonstrations (sèches, `test_winds only renders`) : la même note 8 fois à Life 50 % puis 0 % (flûte, hautbois),
  crescendo de souffle par la pression MPE (flûte, clarinette, hautbois), surfflé de la flûte (octave, douzième, double
  octave), passage du registre de la clarinette, shakuhachi (muraiki, nayashi, meri/kari, yuri), legato (flûte,
  clarinette), jeux d'orgue ajoutés un à un, vent souple de l'orgue (affaissement, tremblant), harmonium (8', céleste,
  16', 4'), accordéon (sec → musette → musette large, bellows shake, soufflet qui se retourne), tour des 16 modèles.

| Preset | crête | efficace |
|---|---|---|
| Night Flute | −4,4 dBFS | −19,9 dBFS |
| Alto Lullaby | −6,4 dBFS | −20,6 dBFS |
| Bass Flute Murmur | −5,3 dBFS | −19,4 dBFS |
| Bamboo Breath | −6,1 dBFS | −21,0 dBFS |
| Bansuri Dawn | −5,6 dBFS | −20,2 dBFS |
| Pan Pipes in Fog | −6,0 dBFS | −20,4 dBFS |
| Ocarina Clay | −7,4 dBFS | −22,0 dBFS |
| Clarinet Low Voice | −6,8 dBFS | −21,9 dBFS |
| Bass Clarinet Shadow | −5,8 dBFS | −25,6 dBFS |
| Oboe Elegy | −5,8 dBFS | −22,3 dBFS |
| Cor Anglais Distance | −7,4 dBFS | −21,7 dBFS |
| Harmonium Hymn | −4,1 dBFS | −21,6 dBFS |
| Reed Organ Dust | −7,2 dBFS | −22,5 dBFS |
| Musette Evening | −4,8 dBFS | −21,5 dBFS |
| Chapel Organ | −5,8 dBFS | −19,3 dBFS |
| Celeste Pipes | −3,2 dBFS | −19,4 dBFS |

## Reproduire

```
cmake --build build && build/tools/penombre_test_winds          # tous les tests et mesures (≈ 1 h, un cœur)
build/tools/penombre_test_winds quick                             # tessitures et notes plus espacées
build/tools/penombre_test_winds only survey pitch organic ...     # tests choisis ; "only calibrate" : tables
build/tools/penombre_test_winds only renders && sh tests/engines/winds/make_mp3.sh   # MP3
MODEL=3 NOTE=62 VEL=0.8 build/tools/penombre_test_winds only probe  # une note : enveloppe, harmoniques
```
`penombre_test_winds only calibrate` imprime les corrections à ajouter aux tables `kCalDb` (niveau),
`kOrganCal` et `kFreeCal` (accord) de `Winds.cpp`. WebAssembly : voir l'en-tête de `bench_winds.cpp`.

## Limites (honnêtes)

* **Je n'ai rien écouté.** Tout est réglé par mesures (régimes, justesse, spectres, centroïdes, bruit, attaques,
  niveaux) et par les données publiées citées. Sont à vérifier à l'oreille : la quantité de souffle des flûtes, le
  caractère de chaque instrument (surtout basson, cor anglais, accordéon dans l'aigu), la chiff de l'orgue, la
  vitesse des vibratos, les effets de voix des presets.
* **Ce qui est publié / mesuré / estimé.** Publiés : équations et ordres de grandeur (MSW, Guillemain, Vergez, Verge,
  Fabre, Benade, Fletcher & Rossing, Töpfer), coupures des réseaux de trous (approchées), rapport ξ du jet (« environ
  une demi-période »), règle du volume de l'anche. Mesurés sur le modèle : tout ce qui est dans les tableaux. Estimés
  (réglés à la mesure sans référence d'instrument réel) : gains de boucle, ψ, ζ, résonances d'anche, coefficient des
  pertes tourbillonnaires, niveaux de turbulence, constantes des anches libres, échelle des tuyaux, dynamique du vent.
* **Anches libres** : forme réduite (amortissement aérodynamique négatif) et non le modèle minimal complet de Millot
  & Baumann, que je n'ai pas fait osciller ; la hauteur monte légèrement avec la pression (l'inverse du sens publié pour
  les lames soufflées-fermées, quelques cents).
* **Registres aigus des anches** : le troisième registre (clés croisées) n'est pas modélisé ; hautbois jusqu'à do6,
  cor anglais sol5, basson sol4, clarinette basse ré5 (au-delà, repli à l'octave) ; le grave du basson s'arrête au sol2
  (en dessous, le fondamental disparaît presque : régime à 3 battements par période). Les tout petits tuyaux ouverts
  de l'orgue (au-dessus de sol♯6) reprennent à l'octave.
* **Surfflé** : les bascules de registre sont physiques (hystérésis) mais l'accord de l'harmonique obtenue prend
  quelques centaines de ms (l'oreille).
* Rayonnement simplifié : un seul point (pavillon / premier trou), pas de directivité ni de rayonnement des trous
  latéraux séparé ; pas de modèle des clés ni des doigtés en fourche ; les transitions legato à travers un registre
  sont un fondu entre deux voix.
* Lames et tuyaux d'orgue sont calculés à ≤ 48 kHz même en Haute (le coût d'un orgue à 4 jeux l'impose).
* Coût mesuré sur une machine partagée.

## Références

* M. E. McIntyre, R. T. Schumacher, J. Woodhouse, « On the oscillations of musical instruments », JASA 74(5), 1983.
* J. O. Smith, « Efficient simulation of the reed-bore and bow-string mechanisms », ICMC 1986.
* Ph. Guillemain, J. Kergomard, Th. Voinier, « Real-time synthesis of clarinet-like instruments using digital impedance
  models », JASA 118(1), 2005.
* C. Vergez, A. Almeida, R. Caussé, X. Rodet, « Toward a simple physical model of double-reed musical instruments:
  influence of aero-dynamical losses in the embouchure on the coupling between the reed and the bore of the
  resonator », Acta Acustica 89, 2003 ; Ph. Guillemain, « A digital synthesis model of double-reed wind instruments »,
  EURASIP JASP 2004(7).
* J.-P. Dalmont, J. Gilbert, J. Kergomard, « Reed instruments, from small to large amplitude periodic oscillations and
  the Helmholtz motion analogy », Acta Acustica 86, 2000 ; J. Kergomard, « Elementary considerations on reed-instrument
  oscillations », in *Mechanics of Musical Instruments*, Springer 1995.
* G. P. Scavone, *An acoustic analysis of single-reed woodwind instruments with an emphasis on design and performance
  issues and digital waveguide modeling techniques*, thèse, Stanford 1997 ; V. Välimäki, M. Karjalainen, « Digital
  waveguide modeling of wind instrument bores constructed of truncated cones », ICMC 1994.
* A. H. Benade, *Fundamentals of Musical Acoustics*, Oxford 1976 (réseau de trous, fréquence de coupure, clé de
  registre, volume de l'anche) ; N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*, Springer 1998
  (pertes visco-thermiques, rayonnement, flûtes, orgue).
* M.-P. Verge, *Aeroacoustics of confined jets, with applications to the physical modeling of recorder-like
  instruments*, thèse, Eindhoven 1995 ; M.-P. Verge, A. Hirschberg, R. Caussé, « Sound production in recorderlike
  instruments II: a simulation model », JASA 101(5), 1997.
* B. Fabre, A. Hirschberg, A. P. J. Wijnands, « Vortex shedding in steady oscillation of a flue organ pipe », Acta
  Acustica 82, 1996 ; P. de la Cuadra, *The sound of oscillating air jets: physics, modeling and simulation in flute-like
  instruments*, thèse, Stanford 2005 ; R. Auvray, B. Fabre, P.-Y. Lagrée, « Regime change and oscillation thresholds in
  recorder-like instruments », JASA 131(2), 2012.
* N. H. Fletcher, « Acoustical correlates of flute performance technique », JASA 57(1), 1975 (vitesse du jet, registres).
* L. Millot, C. Baumann, « A proposal for a minimal model of free reeds », Acta Acustica 93, 2007 ; D. Ricot,
  R. Caussé, N. Misdariis, « Aerodynamic excitation and sound production of blown-closed free reeds without acoustic
  coupling: the example of the accordion reed », JASA 117(4), 2005 ; J. Cottingham et al., travaux sur les anches libres
  (harmonium, accordéon), JASA 1999–2011 ; P. St. Hilaire, T. A. Wilson, G. S. Beavers, « Aerodynamic excitation of the
  harmonium reed », J. Fluid Mech. 49(4), 1971.
* J. Töpfer, *Die Theorie und Praxis des Orgelbaues*, 1888 (échelle des tuyaux) ; J. Angster, A. Miklós, « Sound
  generation of organ pipes », 2009 ; A. W. Nolle, T. Finch, « Starting transients of flue organ pipes in relation to
  pressure rise time », JASA 91(4), 1992 (parole des tuyaux).

Aucun code tiers : tout est écrit d'après les articles.
