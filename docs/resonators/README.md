# Resonators — cloches, bols, gongs, plaques, membranes, bois, pierres et verre

Emplacement 5 du choix « Engine » (`core/src/engines/resonators/`, `kId "resonators"`, nom « Resonators »). Onze objets,
tous en **synthèse modale physique** : chaque note est un objet (une cloche, un bol, une peau…) dont les modes ont des
rapports de fréquence publiés ou calculés, un amortissement propre à chaque mode, des doublets qui battent, une
excitation qui dépend du point de frappe, et deux micros qui entendent chaque mode selon son motif angulaire. Les
objets sont frappés (contact de Hertz), frottés (frottement collé-glissé), et les plaques métalliques deviennent non
linéaires quand on les frappe fort. Tous sont branchés sur la couche organique commune (`organic/Organic.h`).

| `model` | Objet | Hauteur portée par | Excitation naturelle |
|---|---|---|---|
| 0 Church Bell | cloche de tour, accord tierce mineure / tierce majeure / cloche ancienne | la note de frappe = nominal / 2 | battant de fer |
| 1 Handbell | cloche à main anglaise | le mode (2,0) | battant dur, étouffée par le sonneur |
| 2 Singing Bowl | bol chantant de bronze | le mode (2,0) | maillet gainé ; ou bâton (*puja*) qui tourne sur le bord |
| 3 Glass Harmonica | coupe de l'harmonica de verre | le mode (2,0) | doigt mouillé, verre en rotation |
| 4 Tam-tam | grand tam-tam (plaque libre non linéaire) | le mode le plus grave (2,0) | grosse mailloche feutrée |
| 5 Opera Gong | petit gong accordé à glissement de hauteur | le mode axisymétrique (0,1) | baguette de bois |
| 6 Bell Plate | plaque d'acier suspendue | le mode (1,1) | maillet caoutchouc |
| 7 Frame Drum | tambour sur cadre (peau, faible charge d'air) | le mode (0,1) | doigts |
| 8 Timpani | timbale (charge d'air, chaudron) | le mode (1,1) | mailloche feutre |
| 9 Slit Drum | tambour à fente (langue de bois + cavité) | 1er mode de flexion de la langue | maillet caoutchouc |
| 10 Lithophone | dalle de pierre accordée | le mode le plus grave | maillet de bois dur |

Fichiers : `ResonatorVoice.*` (l'objet : banc modal, contact, frottement, plaque non linéaire, bande statistique),
`ResonatorModels.*` (les onze objets : partiels, déclins, formes, battants, frottement), `ResonatorTables.*` (modes de
la membrane et de la plaque circulaire libre, **générés** par `tests/engines/resonators/resonators_modes.py`),
`Resonators.*` (le moteur : voix, organique, expression, geste, sympathie, sortie), `ResonatorPresets.cpp`.
La réverbération, le chorus et les couleurs sont les **effets de voix** de la piste (`vfx.*`) : le moteur n'en refait
aucun, les presets les règlent. Aucun nom de marque.

---

## 1. Modèle physique

### 1.1 Le banc modal

Chaque mode *i* (fréquence ω_i, amortissement σ_i, masse modale M_i pour une forme normalisée à 1 au maximum) obéit à

    M_i (q_i'' + 2 σ_i q_i' + ω_i² q_i) = φS_i F_frappe + φT_i F_frottement − φR_i F_normale − ∂V/∂q_i

intégré par la récurrence exacte (invariante à l'impulsion) sous sa forme bien conditionnée, déjà utilisée par
`lames/` et `electric/` :

    p^{n+1} = r² p^n + A q^n + b f,   q^{n+1} = q^n + p^{n+1},   r = e^{−σk},
    A = −(1−r)² − 4 r sin²(ωk/2),   b = k² (1 + r²) / (2 M_i)

La fréquence de chaque mode est **exacte** à tout taux d'échantillonnage (notes fractionnaires comprises : mesuré
≤ 0,03 cent, §5.2). La sortie est la pression rayonnée prise comme Σ o_i p_i (vitesse modale × poids de rayonnement
× micro) : pas de continu. Les modes au-delà de 0,47 fs sont omis : la synthèse modale ne replie rien, toutes les
qualités tournent au taux de l'hôte, la qualité règle le **nombre de modes** (Éco ½, Haute ×1, Ultra ×1,5).

*Calcul.* Quand rien n'agit sur l'objet, chaque groupe de 8 modes garde son état dans des registres pendant que les
échantillons du bloc défilent (sorties accumulées voie par voie : vectorisation sans réassociation). Quand une force
agit (contact, frottement, plaque non linéaire), deux passes par échantillon en vecteurs de 4 (extensions
vectorielles GCC / Clang : SSE en natif, SIMD128 en WebAssembly ; boucles scalaires pour les autres compilateurs). Les
modes éteints sont mis à zéro avant le domaine dénormal (WebAssembly n'a pas de *flush-to-zero*) : ce seul point
divisait par 6 le coût d'une plaque.

### 1.2 Frappe : contact de Hertz

Le battant (masse m, vitesse v) touche la surface en un point de forme φS. Force F = K η^p + λ K η^p η' (loi de
puissance, pertes de Hunt & Crossley), η = compression. Résolution **linéairement implicite à quadratisation
d'énergie** (Ducceschi, Bilbao, Willemsen & Serafin, JASA 2021) : la force est la solution d'une équation linéaire
par échantillon, l'énergie discrète ne peut que décroître pendant le contact. Une surface rugueuse (fibres du feutre,
peau) fait légèrement scintiller la force (« roughness »).

K est calculé pour donner un temps de contact cible à 1 m/s (δmax = τ v / 2,94, formule de Hertz) ; ensuite le temps
de contact **suit la physique** : il raccourcit avec la vitesse (τ ∝ v^{−(p−1)/(p+1)}) et la brillance croît avec la
vélocité. Battants (temps à 1 m/s, exposant p) : battant de cloche 0,45 ms × taille (le battant grandit avec la
cloche : la brillance relative ne dépend pas de la taille), cloche à main 0,35 ms, maillet de bol 1,4 ms (p 2,2),
verre 0,7 ms, mailloche de tam-tam 6 ms (p 2,6), baguette d'opéra 0,45 ms, plaque 1 ms, doigts 3,5 ms (p 2, pertes
fortes), mailloche de timbale 2,4 ms (p 2,6), tambour à fente 1,1 ms, pierre 0,35 ms. *Beater* remplace le battant
d'origine (Felt, Rubber, Wood, Metal, Hand), *Hardness* multiplie le temps de contact par 4^{1−2h}.
**Estimé** : ces temps cibles (ordres de grandeur de la littérature : feutre de timbale 2–4 ms, Rossing 2000) ;
**mesuré** : les temps obtenus (§5.4).

### 1.3 Frottement : collé-glissé

Le bâton, le doigt, l'archet ou la balle de caoutchouc est appuyé avec une force normale et glisse à une vitesse.
Loi de frottement hyperbolique μ(u) = μd + (μs − μd) v0 / (v0 + |u|), résolue en forme close avec hystérésis
collé / glissé (le solveur de `strings/Waveguide.cpp`, McIntyre–Schumacher–Woodhouse), avec la compliance du bout en
série (cuir, pulpe du doigt, crin : ressort + amortisseur, intégration exacte) et un grain de frottement.

* **Bol** : le bâton tourne autour du bord. Le contact voit, pour chaque composante de doublet d'ordre m, la forme
  cos(m(θ−axe)) en radial et sin(m(θ−axe))/m en tangentiel (anneau inextensible) : le frottement entraîne le motif de
  vibration, qui suit le bâton. Mesuré : le battement de l'enveloppe vaut 2m·Ω/2π (0,94 Hz contre 0,95 attendu au
  réglage par défaut ; 2,34 contre 2,34 Hz à vitesse rapide). Le contact radial est un ressort pressé contre le bord :
  si le bord s'écarte plus que la compression, le bâton décolle et cliquette (Inácio, Henrique & Antunes 2006).
* **Harmonica de verre** : le doigt est fixe, le verre tourne dessous ; dans le repère du verre le contact et les micros
  tournent. Un motif libre (verre frappé) précesse à rebours de la rotation (facteur de Bryan ≈ 0,4 pour (2,0)).
* **Archet** (cloches, gongs, plaques, bois, pierre) et **balle** (membranes : le « gémissement » de la peau) : contact
  fixe.

*Force du joueur.* Une force fixe ne peut pas faire chanter à la fois un bol de 200 g et une cloche de 30 kg. Le
réglage *Pressure* fixe donc le **taux de croissance linéaire** du mode le plus facile (0,4 à 12 s⁻¹) ; la force en
découle : F = 2M/φ² · (σ + g) / |μ'(u_réf)|, où μ' est la pente de la loi de frottement à la vitesse habituelle. La
force reste celle-là si l'on frotte plus vite ou plus lentement : la physique décide (un frottement trop léger et trop
rapide n'accroche presque pas : mesuré, §5.8). Le niveau d'une note frottée est normalisé par le régime collé-glissé
lui-même (la surface suit le bâton : vitesse modale ≈ v/φ).

### 1.4 Plaque non linéaire (tam-tam, gong, plaque)

Structure du couplage de von Kármán en base modale (Ducceschi & Touzé 2015) : un potentiel quartique
V = ½ Σ_s ψ_s², ψ_s = C (u_s · q / h)², avec S directions de « contrainte » u_s de rang 1 (aléatoires par instrument,
pondérées vers les modes aigus, la déformation dans le plan croissant avec la courbure) au lieu des tenseurs complets.
Même schéma à quadratisation d'énergie que le contact : par échantillon, un système S × S (S = 2 en Haute) ; avec
ψ^{n+1/2} = C z^{n+1} z^n la variable auxiliaire n'a pas de dérive. Mesuré : **l'énergie ne croît jamais** sans
apport (plus grande hausse d'un bloc à l'autre : 0, §5.6). La non-linéarité n'est calculée que tant qu'elle compte :
crête de l'énergie d'étirement / énergie > 3·10⁻⁴ (hystérésis, crête tenue 0,2 s — l'énergie d'étirement passe par zéro
deux fois par période, une porte instantanée la coupait et la relançait en ajoutant de l'énergie).

*Bloom* règle la force C (calibrée par mesure : un coup pianissimo reste linéaire, 0,4 % de l'énergie dans
l'étirement ; un coup fortissimo en met 2 % et la cascade s'entend). À Bloom 0 l'objet est exactement linéaire.

### 1.5 Bande statistique (modes non résolus)

Au-dessus du banc, les milliers de modes d'un tam-tam ou d'une peau sont rendus par 2 à 6 bandes de bruit (filtres
passe-bande TPT, vectorisés, gauche et droite décorrélées) dont l'**énergie** suit un bilan d'analyse statistique
(SEA, Lyon & DeJong) : le contact y dépose, à la frappe, l'énergie que son spectre (impulsion de durée τ) donne aux
modes de cette bande ; la cascade non linéaire y transporte l'énergie des modes du haut du banc, de bande en bande ;
chaque bande la perd selon la loi de déclin du modèle, et la main de l'étouffoir l'amortit aussi. Le gain de chaque
bande prolonge celui des modes voisins (même sortie pour la même énergie).

### 1.6 Hauteur qui glisse (gong d'opéra)

Fletcher (1985) : dans une coque peu profonde la fréquence dépend de l'amplitude (raidissement ou amollissement selon
la géométrie). Le modèle déplace la fréquence des modes principaux de *Glide* × 3 demi-tons × E/E_réf (E : énergie de ces
modes, E_réf : celle d'un coup maximal), recalculée par bloc : le son retrouve sa hauteur en s'éteignant. Glide > 0 :
grave quand c'est fort, la hauteur **monte** (le petit gong) ; < 0 : elle descend (le grand). Mesuré §5.7.

### 1.7 Doublets et prise de son

Un objet circulaire réel n'est pas parfaitement symétrique : chaque mode d'ordre m ≥ 1 est un **doublet**, deux
composantes d'axes décalés de π/2m, de fréquences très voisines. Écart relatif par défaut (*Beating* 50 %) : 0,10 %
cloche, 0,12 % cloche à main, 0,35 % bol, 0,06 % verre, 0,4 % tam-tam, 0,5 % tambour sur cadre (× l'individualité de la
touche) ; orientation des axes fixée par touche. Le point de frappe excite chaque composante en cos(m(θ−axe)).

Deux micros font face au côté frappé ; chaque mode est lu à cet endroit avec un **déphasage de ±0,5 rad dans son propre
repère angulaire** entre gauche et droite. Choix perceptif (et non une géométrie fixe) : à la frappe les canaux sont
cohérents (aucun partiel ne s'annule en mono, la fondamentale est au centre), puis l'image tourne entre les
haut-parleurs quand les doublets battent ou quand le bâton fait tourner le motif. Une première version à deux
positions fixes plaçait la fondamentale d'une cloche à main en opposition de phase entre les canaux (−20 dB en mono) :
corrigé. Plaques rectangulaires, bois et pierre : deux points d'écoute sur l'objet.

### 1.8 Les objets

**Cloche de tour** (rapports à la note de frappe = nominal / 2) — accord tierce mineure, d'après Fletcher & Rossing
(1998, tab. 21.1, mesures de Rossing & Perrin 1987 sur une cloche accordée de type Hemony) : bourdon 0,500,
fondamentale 1,000, tierce 1,183, quinte 1,506, nominal 2,000, dixième 2,514, onzième 2,662, douzième 3,011, octave
supérieure 4,166, puis la série (m,1) 5,433 ; 6,796 (*valeurs publiées, reproduites de mémoire : à revérifier sur
l'ouvrage*), prolongée (8,215 ; 9,68 ; 11,17 ; 12,7) et six modes faibles du haut de la paroi (*estimés*). Tierce majeure
(Schoofs et al. 1987) : tierce 1,250 (*le reste estimé*). Cloche ancienne : bourdon trop haut, fondamentale trop basse
(*estimé*). Déclin : T60 du bourdon 30 s × (f_bourdon/100 Hz)^−0,6 (8 à 90 s), loi en f^−0,85, facteurs par partiel (la
tierce dure) — *estimé*, mesuré §5.3 (bourdon 30 s, fondamentale 15 s, tierce 19 s, nominal 9 s pour une cloche en sol 3).
Masse modale 34 kg et battant de 10 kg à 250 Hz, à l'échelle (taille)³.

**Cloche à main** (Rossing & Sathoff 1980 : (2,0) fondamental, (3,0) accordé à la douzième = 3,000) ; (4,0) 5,42,
(5,0) 8,45, (6,0) 11,95, (7,0) 15,9 et trois modes (m,1) faibles : *estimés* d'après la progression d'une coque
mince évasée. T60 du fondamental 16 s à do 5. Les sonneurs l'étouffent sur l'épaule (Damper : poids 0,8).

**Bol chantant** : (2,0) … (8,0) = 1 ; 2,74 ; 5,13 ; 8,16 ; 11,8 ; 15,9 ; 20,4 — *estimés* dans les plages mesurées
par Inácio et al. (2006) et la théorie de l'anneau (1 : 2,83 : 5,42 : 8,77). T60 du fondamental 40 s à 250 Hz, puis
f^−1,1 (mesuré : 44 s, 14 s, 7 s, 4 s). Rayon du bord 25 / f0 m. Frapper plus bas sur la paroi atténue les ordres
élevés, qui vivent près du bord.

**Harmonica de verre** : (2,0) … (7,0) = 1 ; 2,42 ; 4,35 ; 6,8 ; 9,7 ; 13,1 — Rossing (1994) situe (3,0) entre 2,3 et
2,6 × ; *le reste estimé*. Frotté, il chante son (2,0) presque seul, comme l'instrument.

**Tam-tam et gong d'opéra** : modes **exacts** de la plaque circulaire libre de Kirchhoff (ν = 0,33), calculés par
`resonators_modes.py` (équation caractéristique de Leissa 1969 ; vérifié : λ² = 5,262 ; 9,069 ; 12,244 ; 20,51 ;
21,53, soit les valeurs publiées) : rapports 1 : 1,723 : 2,327 : 3,898 : 4,091 : 6,28 : 6,70 : 7,32 … Formes radiales
tabulées sur 33 points. Le tam-tam porte sa hauteur sur (2,0) ; le gong d'opéra sur (0,1), frappé au centre (les
modes d'ordre m ≥ 1 y sont nuls : la frappe excentrée les colore). Une vraie tam-tam n'est pas plate (bord rabattu,
martelage) : *approximation*, avec un désaccord aléatoire de quelques dixièmes de % par mode.

**Plaque d'acier** : modes de la plaque rectangulaire en appui simple, f ∝ (m² + a²n²) (*approximation* d'une plaque
suspendue à bords libres), rapport d'aspect a = 1,05 à 1,70 (*Plate shape*), formes sin(mπx)sin(nπy).

**Membranes** : modes de Bessel (zéros j_mn exacts, 53 modes jusqu'à j = 21) avec **charge d'air** : masse ajoutée
∝ 1/j², f ∝ j/√(1 + c/j²). Une seule constante c = 12,2 donne les rapports mesurés de la timbale
(1,00 : 1,50 : 1,98 : 2,44 : 2,89, Rossing ; obtenu 1 : 1,501 : 1,974 : 2,430 : 2,871) ; l'air du chaudron raidit les
modes axisymétriques (0,n) (∝ 1/j², (0,1) à 0,88 × (1,1)). Tambour sur cadre : c = 1,5 (*estimé*), pas de chaudron
((1,1) à 1,71 × (0,1) au lieu de 1,593 pour la membrane idéale). *Air loading* va de la membrane idéale à 1,6 fois la
charge naturelle. Rayonnement : (0,n) en monopôles (volume déplacé), m ≥ 1 en ka^m/(1+ka^m) ; les (0,n) de la timbale,
qui rayonnent bien, s'éteignent vite (0,22 s). La pression MPE sur une peau la tend (jusqu'à +2 demi-tons), comme la
main du percussionniste.

**Tambour à fente** : langue en porte-à-faux (formes exactes de la poutre encastrée-libre, βL = 1,875 ; 4,694 ;
7,855), modes de torsion (2,3 ×, excités par une frappe décentrée), résonance de cavité (0,94 ×, rayonnante, brève) et
quatre modes du tronc ; bois η ≈ 0,011 (T60 = 2,2/(η f)) — *rapports estimés*, chaque langue un peu différente.

**Lithophone** : dalle irrégulière, 20 modes 1 ; 1,48 ; 2,06 ; 2,62 … tirés ±4,5 % par pierre (fixe pour une
instance), pierre η ≈ 0,0045 — *estimé*.

### 1.9 Résonance sympathique (*Sympathy*)

Quand l'accord change (`setHarmonyPitches`, hauteurs accordées fractionnaires), les objets voisins du même jeu (bols,
cloches, gongs… quatre au plus) sont accordés sur les notes de l'accord, à l'octave propre au modèle ; leurs 6 modes
les plus présents écoutent tout l'instrument. Un nouveau banc ouvre son entrée en 40 ms, l'ancien cesse d'écouter et
sonne encore 0,8 s : pas de glissando ni de clic. Mesuré : −51 dBFS de résonance après un bol dans l'accord, −95 dBFS
après une note étrangère (§5.9).

---

## 2. Couche organique

* **Par note** (`Organic::note`) : vélocité → vitesse du battant (et donc temps de contact, brillance) ; dureté et
  brillance → temps de contact (×e^{−3,5·dureté −1,5·brillance}) ; position → **angle de frappe** sur les objets
  circulaires (±1° à Life 50 : les deux composantes de chaque doublet sont excitées différemment, le battement change de
  phase et de profondeur), rayon sur les plaques et peaux, point le long de la langue ou de la pierre ; déclin → T60 ;
  micro-retard → attaque ; panoramique ; écart des doublets ; bruit → rugosité du contact, grain du frottement ; et
  pour le frottement : hauteur du doigt sous le bord, adhérence. Le bruit propre à la note (rugosité, grain) est un
  mélange, pondéré par Life, de la séquence fixe de la touche et d'une séquence neuve : Life 0 donne des notes
  identiques à l'échantillon près, et la variation croît continûment avec Life.
* **Par touche** (*Wear*) : erreur d'accord (`keyCents`), brillance du battant (`keyBrightness`), déclin (`keyDecay`),
  écart des doublets (`keySpread`), orientation des axes de chaque doublet, désaccord propre de chaque partiel (« la
  fonte » : 0,04–0,3 % pour les partiels accordés d'une cloche, 0,15–1 % pour les autres), position dans le jeu
  (panoramique). Chaque piste est un autre jeu de cloches.
* **Dérive** : la main qui frotte (vitesse ±7 %, force ±12 % à Life 100, marche aléatoire 1/f).
* **Mémoire** : un objet qui sonne encore est refrappé **dans son mouvement** (pas de remise à zéro) ; le contact voit
  la surface en mouvement.
* Le tam-tam amplifie toute différence de coup par sa non-linéarité (chaos) : son joueur est plus régulier (écart de
  vélocité × 0,25, dureté × 0,25) pour rester dans 1–3 %.

---

## 3. Commandes

Première couche (`addLayer`) : **Model**, **Excite** (Auto, Strike, Rub, Strike + Rub), **Strike** (macro : dureté,
dynamique, Bloom), **Strike point**, **Ring** (macro : déclin, amortissement aigu, étouffoir), **Shimmer** (macro :
battement, Bloom, sympathie), **Rub** (macro : pression, vitesse, adhérence), **Space** (macro : largeur, distance).

| Section | Paramètres |
|---|---|
| Model | Model, Excite |
| Strike | Beater (Auto, Felt, Rubber, Wood, Metal, Hand), Hardness, Strike point (50 % = où l'on frappe d'habitude), Dynamics |
| Rub | Rub speed (0,06–1,2 m/s), Pressure (croissance 0,4–12 s⁻¹), Grip, Rub attack (0,05–3 s) |
| Object | Decay (T60 ×0,25–4), HF damping (pente de la loi de déclin), Beating, Bell tuning, Air loading, Plate shape, Bloom, Pitch glide (−100…+100 %) |
| Hands | Damper (50 % = ce que font les joueurs : cloche, bol, gongs résonnent ; cloche à main, peaux étouffées), Sympathy |
| Output | Width (M/S), Distance (absorption de l'air 20 kHz → 4 kHz, −3 dB), Level, Polyphony (1–16) |
| Organic | Life, Wear |

**Expression.** MPE : pression = force du bâton (objet frotté), tension de la peau (membranes), main posée qui amortit
(autres objets frappés, au-delà de 30 %) ; *slide* = vitesse du frottement ; *bend* = hauteur. **Geste du pad** : tant
qu'il est actif, chaque objet qui sonne est frotté à la vitesse du geste et avec la croissance que demande sa pression
(un bol frappé peut ainsi être mis à chanter à la main).

**Voix.** Pool de 24 voix physiques pour 1–16 voix jouables ; une voix volée s'éteint en 50 ms (la plus faible parmi
les relâchées, sinon la plus ancienne) ; changement de modèle : les objets en cours s'éteignent en 30 ms ; une voix
silencieuse (−110 dBFS pendant 0,12 s, sans excitation) se libère.

---

## 4. Presets (16)

Niveaux mesurés par `penombre_audition` (moteur complet, effets de voix, phrase en la mineur) : crêtes de −4,3 à
−7,2 dBFS ; RMS −20 à −25,6 dBFS pour les sons qui résonnent, −29 à −37 dBFS pour les sons brefs et secs (timbales,
tambours, bois, pierre) ; rien au-dessus de −2 dBFS (`presets_levels.txt`).

| # | Nom | Catégorie | Objet et espace |
|---|---|---|---|
| 1 | Vesper Bell | Bells | cloche de tour lointaine, grand Hall (6,5 s, pré-délai 45 ms) |
| 2 | Tintinnabuli | Bells | cloches à main étouffées par les sonneurs, Halo sur l'accord, Chamber |
| 3 | Old Tower | Bells | cloche ancienne usée, bande (Tape), Hall de 9 s |
| 4 | Drowned Bells | Textures | petites cloches, Vibrato lent, Tape, Cloud |
| 5 | Singing Bowl | Bowls | bol frappé puis chanté au bâton, Wood Room |
| 6 | Bowl Garden | Bowls | bols frappés doucement, voisins en sympathie, Shimmer |
| 7 | Armonica | Glass | harmonica de verre au doigt mouillé, Dimension, Cloud |
| 8 | Crystal Halo | Glass | verres frappés, Halo, Plate |
| 9 | Night Tam-tam | Bass | grand tam-tam (Bloom 65 %), Swell, Hall de 8 s |
| 10 | Bowed Tam-tam | Drones | tam-tam à l'archet, Cloud de 10 s |
| 11 | Opera Gong Rise | Gongs | gongs d'opéra dont la hauteur monte, Plate |
| 12 | Iron Plate | Metal | plaque d'acier, Tape, Spring |
| 13 | Kettle Thunder | Bass | timbales, mailloches feutre, Hall |
| 14 | Frame Drum Hands | Drums | tambour sur cadre aux doigts, Wood Room |
| 15 | Slit Drum Garden | Wood & Stone | tambour à fente, Dust, Wood Room |
| 16 | River Stones | Wood & Stone | lithophone, Dimension, Chamber |

---

## 5. Mesures

`build/tools/penombre_test_resonators` (48 kHz ; tables `docs/resonators/*.csv`). Machine partagée (4 cœurs, charge
moyenne 2 à 8 pendant le travail).

### 5.1 Niveau et réponse en vélocité (`level.csv`)

Crête d’une note à vélocité 0,8 sur la note typique de chaque objet : **−13,7 à −15,5 dBFS** (exigence −15 ± 3) ; de
vélocité 0,2 à 1,0 : +14 à +20 dB, et le centroïde spectral de l'attaque monte toujours (ex. tam-tam 102 → 225 Hz,
plaque 288 → 667 Hz, bol 307 → 394 Hz). Étalonnage : estimation analytique (impulsion du battant et formes modales ;
pour le frottement, régime collé-glissé), puis une table de correction par octave mesurée sur cinq touches
(`calibrate`, ±1 dB après convergence).

### 5.2 Hauteur (`pitch.csv`)

Fréquence du partiel qui porte la hauteur (moyenne pondérée par la puissance à ±20 cents : le centre d'un doublet),
sur toute l'étendue de chaque objet, notes fractionnaires (pas de 5,37 demi-tons, décalage 0,31) : **écart maximal
0,03 cent** pour les onze objets (Life 0, Beating 0 ; la cible inclut l'erreur d'accord propre à la touche).

### 5.3 Partiels et déclins (`partials.csv`)

| Objet | Partiel : rapport publié → modèle (mesuré) ; T60 mesuré |
|---|---|
| Cloche, tierce mineure (sol 3) | bourdon 0,500 (30 s) ; fondamentale 1,000 → 1,001 (15 s) ; tierce 1,183 (19 s) ; quinte 1,506 (10 s) ; nominal 2,000 (9 s) ; 2,514 → 2,512 ; 2,662 → 2,659 ; 3,011 → 3,016 ; 4,166 → 4,161 ; 5,433 → 5,429 ; 6,796 → 6,790 |
| Cloche, tierce majeure | tierce 1,250 (18 s), quinte 1,500 → 1,495 |
| Cloche à main (do 5) | (2,0) 1 (16 s), (3,0) 3,000 → 3,001 (4,3 s), (4,0) 5,416 (2,0 s) |
| Bol (la 3) | (2,0) 1 (44 s), (3,0) 2,735 (14 s), (4,0) 5,129 (7,3 s), (5,0) 8,171 (4,4 s) |
| Timbale (la 2) | (1,1) 1 (2,5 s) ; (2,1) 1,50 → 1,501 ; (3,1) 1,98 → 1,974 ; (4,1) 2,44 → 2,430 ; (5,1) 2,89 → 2,871 ; (0,1) 0,881 |
| Tambour sur cadre | (0,1) 1 (0,28 s) ; (1,1) 1,711 (idéal 1,593) ; (2,1) 2,334 (idéal 2,136) |
| Tam-tam (sol 1) | (2,0) 1 (46 s) ; (0,1) 1,723 (31 s) ; (3,0) 2,334 (26 s) ; (1,1) 3,911 (18 s) |

Les écarts modèle/publié de quelques millièmes sont le désaccord de fonte propre à la touche (voulu) ; mesuré contre
mesuré : chaque mode est synthétisé à **moins de 0,1 cent** de sa fréquence conçue.

### 5.4 Temps de contact (`contact.csv`, ms, Hardness 50 %)

| Objet | v 0,2 | v 0,5 | v 0,8 | v 1,0 | dureté 0 / 100 % (v 0,8) |
|---|---|---|---|---|---|
| Cloche (sol 3) | 0,56 | 0,46 | 0,42 | 0,40 | 2,60 / 0,08 |
| Cloche à main | 0,38 | 0,31 | 0,29 | 0,27 | 1,33 / 0,06 |
| Bol | 2,19 | 1,63 | 1,37 | 1,27 | 5,06 / 0,25 |
| Verre | 1,10 | 0,81 | 0,69 | 0,62 | 2,71 / 0,15 |
| Tam-tam | 7,81 | 5,79 | 4,85 | 4,52 | 17,3 / 1,52 |
| Gong d'opéra | 0,62 | 0,52 | 0,48 | 0,46 | 1,63 / 0,06 |
| Plaque | 1,31 | 1,02 | 0,85 | 0,79 | 3,44 / 0,31 |
| Tambour sur cadre | 6,46 | 5,77 | 5,48 | 5,33 | 12,3 / 4,19 |
| Timbale | 6,40 | 5,87 | 5,42 | 5,31 | 8,75 / 0,25 |
| Tambour à fente | 1,33 | 0,98 | 0,83 | 0,77 | 4,46 / 0,17 |
| Lithophone | 0,48 | 0,40 | 0,35 | 0,35 | 1,40 / 0,04 |

(Premier contact ; un rebond éventuel n'est pas compté. Les peaux sont plus longues que la cible à 1 m/s parce que la
peau elle-même cède.)

### 5.5 Organique (`organic.csv`) — 8 frappes identiques, vélocité 0,7

| Objet | Life 50 % : centroïde (écart-type) | hauteur (écart-type / étendue) | niveau | Life 0 |
|---|---|---|---|---|
| Cloche | 0,98 % | 0,18 / 0,53 cent | 0,47 dB | identiques |
| Bol | 2,23 % | 0,35 / 1,10 cent | 0,32 dB | identiques |
| Cloche à main | 1,66 % | 0,17 / 0,51 cent | 0,29 dB | identiques |
| Timbale | 1,04 % | 0,08 / 0,26 cent | 1,29 dB | identiques |
| Tambour à fente | 1,28 % | 0,12 / 0,44 cent | 0,27 dB | identiques |
| Lithophone | 1,28 % | 0,12 / 0,47 cent | 0,96 dB | identiques |
| Tam-tam | 2,54 % | 0,05 / 0,16 cent | 0,13 dB | identiques |
| Harmonica (frotté) | 0,01 % | 0,18 / 0,48 cent | **1,94 dB** | identiques |

Exigence : centroïde 1–3 %, hauteur < 2 cents à Life 50 ; Life 0 identiques (mesuré : écart exactement nul). La cloche
est à la limite basse (0,98 %). L'harmonica frotté chante son (2,0) presque pur : ses notes diffèrent par leur niveau et
leur attaque, pas par leur centroïde (le test vérifie le niveau pour lui).

### 5.6 Tam-tam non linéaire (`bloom.csv`)

Sol 1, pianissimo (0,25) et fortissimo (1,0) : énergie d'étirement jusqu'à 1,7 % et 2,0 % ; à 1,5 s, la bande
2–8 kHz rapportée au son entier a **perdu 4,6 dB** au pianissimo (une plaque linéaire s'assombrit : ses aigus meurent
d'abord) et **gagné 4,2 dB** au fortissimo (la cascade nourrit les aigus) : 8,8 dB d'écart. Énergie (linéaire +
étirement) jamais en hausse sans apport : plus grande hausse mesurée **0**. L'épanouissement est moins spectaculaire que
celui d'un vrai tam-tam (souvent 10–20 dB) : voir §7.

### 5.7 Glissement (`glide.csv`)

Gong d'opéra fa 4 : Glide +50 %, fortissimo : −83 cents à 40 ms, puis la hauteur remonte (+0,5 cent à 2,2 s) ;
mezzo-piano (0,3) : −6 cents. Glide −50 % : +145 cents → +0,3 cent. Fletcher (1985) rapporte des glissements de
l'ordre de un à quelques demi-tons sur les gongs d'opéra (*ordre de grandeur retenu*).

### 5.8 Frottement (`rub.csv`)

| Cas | Montée (−6 dB du régime) | Crête établie | Battement de l'enveloppe |
|---|---|---|---|
| Bol, réglages par défaut | 3,1 s | −18,0 dBFS | 0,94 Hz (rotation : 0,95) |
| Bol, frottement léger et rapide | n'accroche presque pas (7,6 s, −46 dBFS) | | |
| Bol, frottement rapide | 6,9 s | −19,0 dBFS | 2,34 Hz (rotation : 2,34) |
| Bol, frappé puis frotté | — | −18,0 dBFS | 0,94 Hz ; le bâton **cliquette 7 fois** en touchant le bol qui vibre |
| Harmonica de verre | 1,2 s | −19,8 dBFS | |
| Tam-tam à l'archet | 0,7 s | −12,3 dBFS | |
| Plaque à l'archet | 0,34 s | −11,6 dBFS | |
| Peau frottée (balle) | 0,1 s | −13,9 dBFS | |
| Cloche à main à l'archet | 2,0 s | −15,5 dBFS | |

### 5.9 Sympathie, clics, robustesse, allocations

* Sympathie 100 %, bols sur do-mi-sol, bol frappé puis étouffé : résidu **−51 dBFS** après do (dans l'accord),
  **−95 dBFS** après do♯.
* Clics (saut maximal de la dérivée seconde / sa médiane locale, limite 40) : vol de voix 6,1 ; relâchements étouffés
  1,7 à 10,5 ; changements de modèle pendant que ça sonne 3,3 ; sauts de paramètres sur des bols frottés 3,7 ; MPE et
  geste du pad 2,5.
* Fuzz : 36 parcours (44,1 / 48 / 96 / 192 kHz × Éco / Haute / Ultra × 3 graines, paramètres, notes, expression,
  gestes et accords aléatoires) : sortie toujours finie, bornée (crête 1,00 au limiteur de sécurité).
* **0 allocation** en 4000 blocs (setParams, noteOn, noteOff, noteExpression, setLiveGesture, setHarmonyPitches,
  process).

### 5.10 Processeur — 8 notes tenues, 48 kHz

| Cas | natif Éco | natif Haute | WebAssembly Éco | WebAssembly Haute |
|---|---|---|---|---|
| Cloche de tour | 1,1 % | 1,2 % | 1,5 % | 1,4 % |
| Cloche à main | 0,6 % | 0,8 % | 0,9 % | 1,1 % |
| Bol (frappé) | 0,5 % | 0,6 % | 0,8 % | 0,9 % |
| Bol (frotté) | 2,7 % | 2,7 % | 4,8 % | **5,0 %** |
| Harmonica de verre | 0,8 % | 0,9 % | 1,0 % | 1,1 % |
| Tam-tam (mezzo) | 3,0 % | 3,7 % | 3,2 % | 4,3 % |
| Tam-tam (fortissimo) | 2,9 % | 3,9 % | 4,4 % | 4,8 % |
| Gong d'opéra | 1,6 % | 1,8 % | 2,1 % | 2,7 % |
| Plaque | 1,7 % | 2,1 % | 2,1 % | 2,6 % |
| Tambour sur cadre | 0,04 % | 0,05 % | 0,09 % | 0,09 % |
| Timbale | 0,6 % | 0,8 % | 1,2 % | 1,5 % |
| Tambour à fente | 0,11 % | 0,14 % | 0,24 % | 0,29 % |
| Lithophone | 0,21 % | 0,25 % | 0,43 % | 0,50 % |

Natif : g++ 13 -O3 (SSE2), horloge murale, meilleur de 3 (`cpu_native.csv`, `bench_resonators.cpp`) ; WebAssembly :
em++ 7.0.3 -O3 -msimd128, Node 22 (`cpu_wasm.csv`). Le test (`cpu.csv`, temps CPU du processus, meilleur de 3) donne des
valeurs voisines (tam-tam 4,3–4,4 % en Haute, Ultra 6,3 %). **Toutes sous 5 % en Haute** ; l'Éco est moins cher sauf
pour le bol frotté (le coût y est celui du contact, pas des modes). Machine chargée : ±20 %.

---

## 6. Rendus (`renders/resonators_mp3/`, MP3 192 kbit/s, 11 Mo)

* `resonators_01…16_*.mp3` : chaque preset dans le moteur complet avec ses effets de voix, sur la phrase de
  `penombre_audition` (accords et mélodie en la mineur ; ligne grave pour les catégories « Bass »).
* Démonstrations (sèches, normalisées à −3 dBFS) : `demo_same_note_life50_then_0_bowl` / `_bell` (huit frappes à
  Life 50 puis huit à Life 0) ; `demo_tamtam_soft_to_hard` (pp, mp, f, ff : l'épanouissement croît) ;
  `demo_bowl_struck_then_rubbed` (frappé, frotté, frappé puis frotté) ; `demo_bell_partials_and_tunings` (bourdon,
  fondamentale, tierce, quinte, nominal en sons purs, puis la cloche en tierce mineure, tierce majeure, ancienne) ;
  `demo_membrane_air_loading` (charge d'air 0 / 50 / 100 % sur une timbale, puis le tambour sur cadre au centre et au
  bord) ; `demo_glass_harmonica` ; `demo_opera_gong_glide` (glissement montant puis descendant).

---

## 7. Limites (honnêtes)

* **Je n'ai rien écouté.** Tout est réglé par mesures et d'après la littérature. À vérifier à l'oreille : la beauté des
  presets ; la balance entre partiels (poids de frappe et de rayonnement *estimés*) ; la couleur de la bande statistique
  (tam-tam, peaux) ; le caractère du frottement (grain, montée) ; la profondeur du battement des doublets.
* **Publié** : rapports de la cloche en tierce mineure (Fletcher & Rossing, reproduits de mémoire : à revérifier), tierce
  majeure 1,25, douzième de la cloche à main, rapports de la timbale (1,50 / 1,98 / 2,44 / 2,89). **Calculé** : zéros de
  Bessel, modes de la plaque circulaire libre (Leissa), formes de la poutre encastrée-libre. **Estimé** : partiels
  supérieurs de la cloche à main, du bol, du verre ; tambour à fente ; lithophone ; cloche ancienne ; toutes les lois de
  déclin, les temps de contact cibles, les masses, les coefficients de frottement, la force non linéaire, les gains de
  la bande statistique.
* Les **tenseurs de von Kármán** sont remplacés par 2 (Haute) ou 3 (Ultra) directions de rang 1 aléatoires : la
  structure (potentiel quartique, conservation d'énergie, raidissement) est la bonne, les coefficients ne viennent pas
  d'une plaque réelle. L'épanouissement du tam-tam (+4 dB d'aigus à 1,5 s au fortissimo) est plus modeste que sur un
  vrai tam-tam ; une force plus grande le renforce mais rend chaque coup plus imprévisible (chaos) et plus cher.
* **Cliquetis du bol à haute vitesse** : dans notre modèle le motif de vibration s'aligne sur le bâton avec un nœud
  radial au contact, donc le bâton ne décolle pas en régime établi ; il cliquette seulement quand il touche un bol qui
  vibre dans une autre orientation (frappé puis frotté). Inácio et al. obtiennent aussi un cliquetis à haute vitesse
  grâce au retard du motif sur le bâton : non reproduit.
* La plaque est en appui simple (une plaque suspendue a des bords libres) ; le tam-tam et le gong d'opéra sont des
  plaques plates (pas de bord rabattu ni de dôme) ; le glissement du gong est une loi d'amplitude imposée (Fletcher), pas
  une coque peu profonde simulée.
* La prise de son « par mode » est un choix perceptif, pas une géométrie de micros réelle (§1.7).
* Le niveau d'une note frottée dépend fortement de l'objet et du registre : normalisé par le régime collé-glissé puis
  corrigé par une table ; les cloches graves et le lithophone frottés atteignent leur régime lentement (correction de
  +10 à +19 dB dans le grave).
* Le bol frotté coûte 5,0 % d'un cœur en WebAssembly pour huit notes (limite exacte de l'exigence).
* Sympathie : 4 objets × 6 modes, pas les modes complets des voisins.

## 8. Reproduire

Depuis la racine du dépôt :

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPENOMBRE_BUILD_PLUGIN=OFF && cmake --build build
    build/tools/penombre_test_resonators                 # tous les tests et les tables docs/resonators/*.csv
    build/tools/penombre_test_resonators only calibrate  # tables de niveau à recopier dans levelTrim()
    build/tools/penombre_audition resonators renders/resonators_mp3 mp3
    sh tests/engines/resonators/make_mp3.sh              # démonstrations (après le test « renders »)
    python3 tests/engines/resonators/resonators_modes.py # régénère ResonatorTables.cpp (numpy, scipy)
    # processeur : voir l'en-tête de tests/engines/resonators/bench_resonators.cpp (natif et em++ / node)

`quick` raccourcit les tests, `only <test> …` en choisit (level pitch partials contact organic bloom glide rub sympathy
clicks fuzz alloc cpu renders ; calibrate seulement sur demande).

## Références

* T. D. Rossing, R. Perrin, « Vibrations of bells », *Applied Acoustics* 20, 1987.
* N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*, 2ᵉ éd., Springer, 1998 (ch. 18 timbales et
  tambours, ch. 20 gongs et tam-tams, ch. 21 cloches).
* T. D. Rossing, *Science of Percussion Instruments*, World Scientific, 2000.
* T. D. Rossing, H. J. Sathoff, « Modes of vibration and sound radiation from tuned handbells », *JASA* 68, 1980.
* A. J. G. Schoofs, F. van Asperen, P. Maas, A. Lehr, « Computation of bell profiles using structural optimization »,
  *Computers & Structures* 26, 1987 (cloche en tierce majeure).
* O. Inácio, L. Henrique, J. Antunes, « The dynamics of Tibetan singing bowls », *Acta Acustica united with Acustica* 92,
  2006.
* T. D. Rossing, « Acoustics of the glass harmonica », *JASA* 95, 1994.
* G. H. Bryan, « On the beats in the vibrations of a revolving cylinder or bell », *Proc. Cambridge Phil. Soc.* 7, 1890.
* A. W. Leissa, *Vibration of Plates*, NASA SP-160, 1969.
* M. Ducceschi, C. Touzé, « Modal approach for nonlinear vibrations of damped impacted plates: application to sound
  synthesis of gongs and cymbals », *J. Sound Vib.* 344, 2015.
* M. Ducceschi, O. Cadot, C. Touzé, S. Bilbao, « Dynamics of the wave turbulence spectrum in vibrating plates », *Physica
  D* 280, 2014.
* M. Ducceschi, S. Bilbao, S. Willemsen, S. Serafin, « Linearly-implicit schemes for collisions in musical acoustics
  based on energy quadratisation », *JASA* 149, 2021.
* N. H. Fletcher, « Nonlinear frequency shifts in quasispherical-cap shells: pitch glide in Chinese gongs », *JASA* 78,
  1985 ; K. A. Legge, N. H. Fletcher, « Nonlinearity, chaos, and the sound of shallow gongs », *JASA* 86, 1989.
* K. H. Hunt, F. R. E. Crossley, « Coefficient of restitution interpreted as damping in vibroimpact », *J. Appl. Mech.*
  42, 1975.
* M. E. McIntyre, R. T. Schumacher, J. Woodhouse, « On the oscillations of musical instruments », *JASA* 74, 1983 ;
  J. Woodhouse, « Bowed string simulation using a thermal friction model », *Acta Acustica* 89, 2003.
* R. H. Lyon, R. G. DeJong, *Theory and Application of Statistical Energy Analysis*, Butterworth-Heinemann, 1995.
* A. Chaigne, C. Lambourg, « Time-domain simulation of damped impacted plates », *JASA* 109, 2001 (lois
  d'amortissement).

Aucun code tiers : tout est écrit d'après les articles.
