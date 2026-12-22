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

MEASUREMENTS_PLACEHOLDER
