# Lames (« Mallets ») — percussions accordées en modèles physiques

Emplacement n° 4 de Pénombre (`kId = "lames"`, affiché **Mallets**), `core/src/engines/Lames.*` et
`core/src/engines/lames/`. Douze instruments rendus par **synthèse modale pilotée par la physique** : chaque note est
un vrai objet (barre, tige, lame, langue, champ de tôle, disque, coupe de verre) dont les modes viennent de la théorie
des poutres de Timoshenko (éléments finis) ou de mesures publiées, frappé ou pincé par un **contact non linéaire**
(loi de puissance de Hertz / feutre, hystérésis de Hunt-Crossley) résolu sans itération avec un bilan d'énergie garanti.
Autour de chaque objet : étouffoirs, pédale et mains, résonateurs d'air (tubes, boîtes, cavité de Helmholtz), caisse,
grésillement, objets sympathiques, mécanique. Deux instruments peuvent être **mélangés** physiquement.

Version de décembre 2026 (cahier des charges `docs/MOTEURS_V2.md`) :
- **marimba** (palissandre, barres creusées 1 : 4 : 10) et **vibraphone** (aluminium, 1 : 4, moteur et disques,
  pédale), tubes quart d'onde sous chaque barre, maillets de laine et de corde ;
- **couche organique** (`organic/Organic.h`) : chaque note légèrement différente, chaque touche avec ses défauts ;
- **première couche** à huit commandes (`addLayer`), noms anglais, paramètres `pedal`, `motor`, `motorspeed`, `roll`,
  `octave`, `level`, `life`, `wear` ;
- **16 presets** avec leurs effets de voix ; démonstrations et rendus des presets dans `renders/lames_mp3/`.

Aucun échantillon : tout est calculé. **Je n'ai rien écouté** : tout ce qui suit est mesuré sur les rendus, estimé, ou
repris de la littérature, et chaque chiffre dit lequel.

| Fichier | Rôle |
|---|---|
| `Lames.h/.cpp` | l'instrument : paramètres, première couche, voix, couche organique, pédale, moteur, roulement |
| `lames/LamesModels.*` | les objets : matériaux, géométrie, pertes, maillets, caisses ; `designSet()` |
| `lames/LamesVoice.*` | un objet modal + contact quadratisé, tubes (et leurs disques), retard d'attaque |
| `lames/LamesShared.*` | caisse, cavité, capsules, objets sympathiques (harmonie microtonale), mécanique |
| `lames/LamesTables.cpp`, `LamesTunedTables.cpp` | tables modales générées (`lames_modes.py`, `lames_tuned_bars.py`) |
| `lames/LamesPresets.cpp` | les 16 presets |
| `tests/engines/lames/` | `test_lames.cpp` (cible `penombre_test_lames`), `bench_lames.cpp` (CPU WebAssembly), scripts Python |

---

## 1. Première couche (8 commandes) et réglages de détail

| Emplacement | Commande | Rôle |
|---|---|---|
| 1 | **Model** (`model`) | l'instrument (12 choix) |
| 2 | **Mallet** (macro `m_strike`) | dureté du maillet +0,4, dynamique +0,1, proximité +0,15 |
| 3 | **Strike point** (`position`) | point de frappe (0,3 = l'endroit habituel du modèle) |
| 4 | **Sustain** (macro `m_ring`) | résonance +0,4, amorti aigu −0,3, étouffoir −0,35, pédale +0,5, sympathie +0,2 |
| 5 | **Resonators** (macro `m_body`) | tubes / cavité +0,45, caisse +0,4, mécanique +0,25 |
| 6 | **Motion** (macro `m_motion`) | vitesse du moteur +0,45, battement +0,3, Life +0,3 |
| 7 | **Character** (macro `m_char`) | Wear +0,4, grésillement +0,45, désaccord +0,2, couplage +0,3, forme +0,15 |
| 8 | **Space** (macro `m_space`) | largeur +0,4, proximité −0,35 |

(Profondeurs : décalage normalisé à +100 %. `m_strike`, `m_ring` gardent leurs identifiants : scènes et tests.)

Réglages de détail (`tN.lames.<id>`, valeurs 0..1 affichées en %) :

| Section | id | Nom | Plage (défaut) | Effet physique |
|---|---|---|---|---|
| Model | `model` | Model | 12 choix (Marimba) | l'objet, son matériau, sa géométrie, son maillet, sa caisse |
| | `modelb` | Model B | Auto + 12 (Auto) | second objet des mélanges |
| | `blend` | Blend | 0..1 (0) | poids des deux objets |
| | `blendmode` | Blend type | Parallel / Morph | deux objets sous un même contact / un objet intermédiaire |
| | `octave` | Octave | −2..+3 (0) | transposition exacte (instruments transpositeurs : glockenspiel, célesta…) |
| Mallet | `exciter` | Mallet | Auto, Brass, Plastic, Rubber, Yarn, Felt, Wood, Finger, Thumb, Pin | masse, raideur, exposant, hystérésis ; pinceurs |
| | `hardness` | Hardness | 0..1 (0,5) | raideur du contact ±1 décade (→ durée du contact) |
| | `position` | Strike point | 0..1 (0,3) | point d'excitation (formes modales) |
| | `dynamics` | Dynamics | 0..1 (0,5) | loi vélocité → vitesse de frappe (exposant 0,6 .. 2) |
| | `roll` | Roll | 0..1 (0) | roulement des notes tenues : 0 = non, puis 4 à 18 coups/s, deux maillets |
| Bar | `shape` | Shape | −1..1 (0) | géométrie autour de la valeur nominale (marimba / vibraphone : −1 barre non creusée, 0 accordée, +1 creusée plus) |
| | `decay` | Sustain | 0..1 (0,5) | toutes les pertes ×4 .. ÷4 |
| | `hfdamp` | HF damping | 0..1 (0,5) | pertes structurelles ×2^u, aiguës ×8^u |
| | `detune` | Detune | 0..1 (0) | désaccord (±25 cents) et partiels |
| | `beat` | Beat | 0..1 (0,5) | paires désaccordées (ombak, dents jumelles) |
| | `nonlin` | Coupling | 0..1 (0,5) | non-linéarité quadratique de la coque (handpan) |
| | `modes` | Modes | 8..48 (28) | modes par objet |
| Damper | `damper` | Damper | 0..1 (0,3) | étouffoir / main au relâchement de la touche |
| | `pedal` | Pedal | 0..1 (0) | pédale : lève l'étouffoir (1 = tout résonne) ; relâchée, elle étouffe ce qui résonne encore |
| Body | `body` | Body | 0..1 (0,5) | caisse / coque / boîte / cadre |
| | `resonator` | Resonator | 0..1 (0,5) | tubes, boîtes, cavité (0,5 = niveau étalonné) |
| | `resotune` | Reso tuning | ±12 demi-tons (0) | accord des résonateurs d'air |
| | `buzz` | Buzz | 0..1 (0,3) | capsules / pièces lâches |
| | `mech` | Mechanics | 0..1 (0,3) | chocs d'action, régulateur |
| | `sympathy` | Sympathy | 0..1 (0,3) | autres barres / champs accordés sur l'harmonie |
| Motor | `motor` | Motor | Off / On (Off) | disques tournants dans les tubes |
| | `motorspeed` | Motor speed | 0,5..12 Hz (4,5) | vitesse du trémolo (deux ouvertures par tour) |
| Space | `width` | Width | 0..1 (0,6) | image stéréo |
| | `proximity` | Proximity | 0..1 (0,5) | micro proche : plus de partiels aigus |
| | `level` | Level | −24..+12 dB (0) | niveau de sortie (équilibre des presets) |
| Play | `voices` | Polyphony | 1..12 (10) | polyphonie (16 voix physiques : les voix volées s'éteignent en 8 ms) |
| Organic | `life`, `wear` | Life, Wear | 0..100 % (50, 30) | couche organique (§4) |

Expression : **pression** MPE = main posée (sourdine) ; sur le kalimba, la main couvre le trou. **Glissé** (CC74) = accord
des résonateurs d'air. **Bend** = hauteur. **Geste** (page BOW) : roulement. **Harmonie** (`setHarmonyPitches`, hauteurs
fractionnaires et période de l'accordage) : accorde les objets sympathiques.

Le moteur garde les **indices des modèles** des versions précédentes (projets et scènes enregistrés) : marimba et
vibraphone sont ajoutés en 11e et 12e positions. La grille de l'interface (`web/app.js`, `choices.slice(0, 12)`) montre
exactement les 12 modèles : aucune modification du web n'était nécessaire.

---

## 2. Les instruments

Hauteur : le mode fondamental est exactement à la fréquence de la note (notes fractionnaires comprises), plus l'erreur
d'accord propre à la touche (couche organique, §4).

| Modèle | Objet et physique | Maillet « Auto » | Autour |
|---|---|---|---|
| **Toy Piano** | tiges d'acier rondes encastrées (console de Timoshenko 1 : 6,23 : 17,3), deux polarisations | petit marteau de bois gradué | caisse qui grésille, chocs de touches |
| **Glockenspiel** | barres d'acier libres-libres (1 : 2,73 : 5,3 ; 2,64 en haut), torsion | maillet plastique | châssis |
| **Celesta** | plaques d'acier minces | marteau de feutre gradué | boîte accordée sous chaque plaque, étouffoirs |
| **Music Box** | dents de peigne lestées (f2/f1 6,2 à 13), dents jumelles | ergot d'acier | boîte, régulateur, bourdonnement de l'étouffoir |
| **Kalimba** | lames d'acier à ressort (f2/f1 5,26 .. 6,41 ; Chapman : 5,3 .. 6,8) | pouce | table, boîte de Helmholtz, capsules |
| **Handpan** | champs 1 : 2 : 3 + modes non accordés, l'octave nourrie par le fondamental | doigt | coque, cavité du Gu (85 Hz), champs sympathiques |
| **Tongue Drum** | langues coniques à encastrement élastique (f2/f1 3,9 ; torsion) | maillet caoutchouc | cuve, cavité (115 Hz) |
| **Gendèr** | lames de bronze bombées (1 : 2,62 : 5,05), paires battant à 5,5 Hz (ombak) | panggul rembourré | tubes de bambou |
| **Crotales** | disques B20 : (3,0)/(2,0) = 2,0, (4,0)/(2,0) = 3,5 (Deutsch et al. 2004) | laiton | — |
| **Glasses** | coupes à vin accordées à l'eau, doublets | baguette de bois | — |
| **Marimba** | palissandre, creusée **1 : 4 : 10** exactement (éléments finis), torsion | laine graduée | tube quart d'onde sous chaque barre, cadre |
| **Vibraphone** | aluminium, creusée **1 : 4** (le 3e partiel tombe à 9,3–9,4) | corde | tubes à disques motorisés, barre d'étouffoir + pédale |

Mélanges (« Model B », « Blend », « Blend type ») : **Parallel** = deux objets sous le même maillet (chaque objet sonne
avec ses modes, le maillet ressent les deux) ; **Morph** = un objet dont chaque mode est interpolé entre A et B. « Auto »
choisit le partenaire naturel (marimba ↔ vibraphone, piano jouet ↔ glockenspiel, kalimba ↔ boîte à musique…).

---

## 3. Marimba et vibraphone

### Barres creusées (`lames_tuned_bars.py` → `LamesTunedTables.cpp`)

Une barre de marimba est une barre libre-libre dont le milieu est creusé par en dessous : amincir le milieu baisse
beaucoup plus le fondamental (qui y courbe la barre) que le deuxième mode (qui y a un nœud). Le facteur amène ainsi le
premier partiel à deux octaves (4 f1) et, en façonnant l'arche, le second à trois octaves et une tierce (10 f1)
(Moore 1970 ; Bork 1995 ; Petrolito & Legge 1997 ; Fletcher & Rossing 1998, ch. 19). Le vibraphone est creusé de même
mais accordé 1 : 4 seulement.

Modèle : la poutre de Timoshenko de `lames_modes.py` (600 éléments), bois orthotrope (**E/G = 14 le long du fil,
estimé** ; coefficient de cisaillement 5/6), aluminium ν = 0,33. Profil h(x) = h0 (1 − c1 a(x; 0,35) − c2 a(x; 0,10)),
a(x; w) = max(0, 1 − ((x − ½)/w)²) : une arche large sur 70 % de la longueur et un terme étroit au centre.
**Mesuré** (sur le modèle) : une arche unique, quelles que soient sa largeur et son exposant, plafonne vers
1 : 4,15 : 9,8 ; le second terme (c2 < 0 : une arête un peu plus épaisse au milieu de l'arche, la coupe la plus profonde
de part et d'autre du centre, comme sur les vraies barres) atteint les deux cibles exactement. Pour chaque élancement
h0/L (0,02 à 0,13), (c1, c2) est résolu par moindres carrés (marimba) ou c1 par dichotomie (vibraphone) :

| | c1 | c2 | épaisseur au plus mince | Ω1 | rapports obtenus | nœud du fondamental |
|---|---|---|---|---|---|---|
| marimba, h/L 0,035 → 0,13 | 0,739 → 0,837 | −0,063 → −0,079 | 0,32 → 0,23 h0 | 6,36 → 4,33 | 1 : 4,0000 : 10,0000 : 17,2 → 16,0 | 0,185 → 0,175 L |
| vibraphone, h/L 0,035 → 0,13 | 0,641 → 0,679 | 0 | 0,36 → 0,32 h0 | 7,73 → 6,69 | 1 : 4,0000 : 9,38 → 9,28 | 0,192 → 0,189 L |

La table a un second axe, la géométrie (Shape) : −1 barre uniforme, −0,5 moitié de la coupe, 0 barre accordée, +0,5 / +1
arche plus profonde. Les cordons tiennent la barre aux nœuds calculés du fondamental ; les modes de torsion sont
abaissés par le milieu aminci (quotient de Rayleigh sur le profil : 0,44 / 0,77 / 0,88 de la barre uniforme).

Dimensions qui en résultent (**estimées** : épaisseur 22 mm, largeur 52 mm à C4 et ∝ f^−0,12 pour le marimba ;
12,7 mm, 46 mm à F4 et ∝ f^−0,18 pour le vibraphone ; palissandre E = 19 GPa, ρ = 1000 kg/m³ d'après Holz 1996 ;
aluminium 6061 E = 69 GPa, ρ = 2700) : marimba C2 0,64 m × 61 mm, C4 0,31 m, C5 0,20 m ; vibraphone F3 0,36 m,
C4 0,29 m, C5 0,21 m. Ordres de grandeur des instruments réels (C2 ≈ 0,58 m, F3 ≈ 0,37 m) : le modèle est un peu long
dans le grave du marimba (les vraies barres graves sont plus épaisses).

### Pertes

Bois : facteur de perte η = 0,0055 (**estimé** ; Holz 1996 donne tan δ ≈ 0,006 pour le palissandre), donc chaque partiel
s'éteint à peu près en proportion de sa fréquence (4 f1 dure un quart, 10 f1 un dixième du fondamental : la barre
sonne « boisée »). T60 de la barre seule ancré à 1,4 s à C4, ∝ f^−0,75 (**estimé**). Aluminium : η = 3·10⁻⁴, barre seule
20 s à F3, ∝ f^−0,65 (**estimé** ; Rossing parle de « plusieurs dizaines de secondes » pour les graves).

### Tubes

Sous chaque barre, un tube fermé (résonances f et ≈ 2,98 f), facteur de qualité 40 (marimba) et 45 (vibraphone,
**estimés**), excité par la vitesse volumique de la barre sous l'embouchure et rayonnant ; l'énergie qu'il prend est un
amortissement ajouté au fondamental (couplage dans un seul sens) : une fois le décroissement de la barre au réglage
nominal, moins dans l'aigu (∝ (f_ref/f)^0,4) et moins si le tube est désaccordé (résonance de qualité Q). Chaque tube est
légèrement désaccordé par rapport à sa barre (0,2 % + 0,8 % × Wear d'écart-type : facteur, température). Le temps de
montée du tube (Q/πf : 0,2 s à C2, 24 ms à C5) donne la « floraison » du grave. Corrigé dans cette version : un tube
gardait autrefois son air remis à zéro quand la même barre était refrappée (clic de 54 dB au-dessus de la frappe ;
gendèr et célesta aussi) ; l'air continue désormais de bouger.

### Maillets

Marimba : laine sur noyau de caoutchouc, couche douce en loi de puissance (p = 2,6), 24 g ; **gradués** comme ceux d'un
marimbiste (plus doux et plus lourds pour le grave : K ∝ (f/262)^1, m ∝ (f/262)^−0,15). Vibraphone : corde serrée sur
caoutchouc, plus dure et plus légère. Durées de contact **mesurées** à vélocité 0,8 : tableau du §7 (marimba C4 :
2,2 / 0,95 / 0,47 ms à Hardness 0 / 0,5 / 1 ; vibraphone F4 : 1,4 / 0,69 / 0,33 ms). Ordres de grandeur **publiés** pour
des maillets de laine : 0,5 à 4 ms.

### Étouffoir et pédale

Au relâchement d'une touche, l'étouffoir agit avec la force `damper × (1 − pedal)`. Pédale enfoncée (1) : tout résonne ;
relâchée pendant que des notes sonnent, elles sont étouffées (lissage 15 ms : pas de clic). Le paramètre se module (LFO,
automation) comme une vraie pédale ; demi-pédale = contact léger du feutre. Vibraphone : T60 0,33 s pédale levée,
7,3 s pédale enfoncée (§7).

### Moteur du vibraphone

Des disques sur un arbre (un par rangée : naturelles et altérations, déphasées) tournent dans le haut des tubes. Un disque
fermé laisse 15 % du couplage (**estimé**) et abaisse le tube de 0,35 demi-ton (correction d'extrémité ajoutée,
**estimé**) ; l'ouverture varie en sin² de l'angle : deux ouvertures par tour, la vitesse affichée est celle du trémolo.
L'ouverture règle à la fois l'entrée du tube et son rayonnement (réciprocité : même orifice), la charge sur la barre et
l'accord du tube ; elle est interpolée sur chaque bloc. Le moteur démarre et ralentit en 0,6 s ; à l'arrêt, les disques
sont tournés ouverts (son pur). Sa vitesse dérive très légèrement (Drift, Life). **Mesuré** : le fondamental (rayonné
surtout par le tube) est modulé de 10,4 / 9,0 / 6,9 dB crête à crête à 2 / 5 / 9 Hz — moins vite, l'inertie du tube
lisse — et le 4e partiel (rayonné par la barre) de 0,1 dB seulement : la couleur change avec le trémolo (centroïde ±16 %).
Moteur arrêté : 0,8 dB.

### Roulement (`roll`)

Les notes tenues sont refrappées par deux maillets en alternance (4 + 14 × Roll coups/s), chaque coup un peu différent
en force, en point de frappe et en instant (davantage avec Life) ; la barre garde son mouvement entre les coups.

---

## 4. Couche organique

`Organic` par instance (graine = piste et emplacement, `setInstanceSeed`), paramètres Life et Wear.

| Écart | Ce qu'il devient ici |
|---|---|
| `note()` vélocité | vitesse du maillet (et, par la loi de contact, durée du contact et brillance) |
| `note()` dureté | décalage de Hardness, pondéré par modèle (0,1 pour le tambour à langues, très sensible ; 1 pour les barres) |
| `note()` position | point de frappe, pondéré par modèle : un maillet tenu à la main erre d'environ 1 % de la barre à Life 50 % ; une mécanique (piano jouet, célesta, ergots) frappe où elle est réglée ; plus le décentrage latéral (torsion) en proportion |
| `note()` brillance, déclin | amorti aigu et Sustain de la voix |
| `note()` micro-retard | retard de la frappe (0 à ~3 ms), compté à l'échantillon dans la voix |
| `note()` stéréo, bruit | position de la note, bruit de contact ; chaque note a sa graine de bruit (fixe à Life 0) |
| `note()` hauteur | 15 % seulement (une barre a une hauteur), plus une dérive lente commune (température, ±0,6 cent × Life) |
| `keyCents` | erreur d'accord de chaque barre / tige / lame |
| `keyGauss` | accord des deux premiers partiels de chaque barre (2 + 12 × Wear cents, 3 + 18 × Wear), accord de chaque tube, battement de chaque paire (2 % + 25 % × Wear), angle de chaque disque |
| `keyBrightness`, `keyDecay` | voicing et décroissance de chaque touche |
| `memory()` | action fatiguée d'un clavier joué vite (piano jouet, célesta : la frappe suivante plus faible) ; une barre qui sonne encore et qu'on refrappe garde son mouvement (le maillet rencontre une barre qui bouge) |

Life 0 donne des notes identiques à l'échantillon près (mesuré : différence −240 dB, soit nulle) ; les mesures du §7
partent du repos (les modes non étouffés de la note précédente sont arrêtés avant chaque note).

---

## 5. Numérique

Objet modal : M_i (q̈ + 2σ_i q̇ + ω_i² q) = φ_i F, récurrence exacte (invariance impulsionnelle) sous forme bien
conditionnée p⁺ = r² p + A q + b F, q⁺ = q + p⁺ ; modes par groupes de 8, modes au-dessus de 22 kHz omis (inaudibles,
le décimateur les retirerait). Contact : F = V'(η) + λ K η^p η̇, quadratisation de l'énergie (Ducceschi, Bilbao,
Willemsen, Serafin 2021) : linéaire en la force, sans itération, l'énergie discrète ne peut que décroître par le contact.
Étouffoirs : amortisseurs ponctuels (R = 2σM/φ²). Parties partagées : caisse (modes excités par les forces aux supports),
cavité de Helmholtz, capsules (contact unilatéral), jusqu'à 12 objets sympathiques × 3 modes accordés sur l'harmonie
en cours (hauteurs fractionnaires, période de l'accordage), mécanique. Qualité Éco : taux de l'hôte ; Haute / Ultra : 2×.
Aucune allocation ni verrou dans `setParams`, `noteOn`, `noteOff`, `process`.

---

## 6. Presets (`lames/LamesPresets.cpp`)

Niveaux **mesurés** avec `build/tools/penombre_audition lames` (phrase de l'outil, moteur complet avec effets de voix).
`octave` place la phrase dans le registre de l'instrument, comme on écrit ses parties.

| # | Nom | Catégorie | Modèle et réglages | Effets de voix | Crête / RMS (dBFS) |
|---|---|---|---|---|---|
| 1 | Rosewood Lullaby | Marimba | laine douce, tubes 0,55 | Halo 22 %, Wood Room 1,6 s | −3,7 / −29,4 |
| 2 | Glass Pulse | Marimba | maillets moyens, Life 40 | Chamber 1,3 s | −3,6 / −29,6 |
| 3 | Rolled Dusk | Pads | Roll 0,45, maillets doux | Swell 40 %, Hall 3,5 s | −4,5 / −20,1 |
| 4 | Woody Bass | Bass | octave +1, maillets très doux, tubes 0,6 | Wood Room 1,2 s | −5,3 / −20,4 |
| 5 | Midnight Vibes | Vibraphone | moteur 3,2 Hz, pédale | Hall 2,8 s | −6,3 / −25,6 |
| 6 | Still Vibes | Vibraphone | moteur arrêté, demi-pédale | Plate 2,2 s | −4,7 / −25,1 |
| 7 | Halo Bars | Ambient | frappe au centre, très doux, pédale | Halo 50 %, Cloud 7 s | −5,1 / −24,4 |
| 8 | Moonlit Blend | Ambient | marimba + vibraphone en parallèle, moteur 2,2 Hz | Dimension, Hall 4 s | −4,0 / −28,2 |
| 9 | Music Box Memory | Toys | boîte à musique, régulateur, Wear 45 | Tape 35 %, Wood Room | −6,0 / −27,8 |
| 10 | Nursery Toy Piano | Toys | piano jouet, grésillement, Wear 60 | Wood Room 1,2 s | −4,4 / −30,1 |
| 11 | Celesta Snow | Bells | célesta | Swell 25 %, Hall 3 s | −5,3 / −26,7 |
| 12 | Glockenspiel Stars | Bells | glockenspiel, octave +2, plastique doux | Shimmer 4 s | −5,4 / −26,8 |
| 13 | Kalimba Hearth | Plucked | kalimba, capsules | Tape 18 %, Wood Room | −5,7 / −29,0 |
| 14 | Handpan Tide | World | handpan + 25 % tambour à langues, sympathie | Cloud 5 s | −6,6 / −21,3 |
| 15 | Gendèr Ombak | World | gendèr, ombak nominal | Hall 2,8 s | −3,5 / −25,0 |
| 16 | Glass Harmonics | Ambient | verres + 25 % crotales | Halo 40 %, Cloud 6 s | −5,2 / −24,2 |

Les sons courts et secs (marimba, piano jouet, kalimba) ont un RMS plus bas que les nappes : c'est la phrase, pas le
niveau des notes. Le handpan est intrinsèquement fort quand ses notes se superposent (T60 ~7 s, l'octave qui
s'épanouit) : son preset est à −19 dB. (Mesures après la fusion de `main` du 22 décembre.)

---

## 7. Mesures (`build/tools/penombre_test_lames`, tables CSV et figures dans ce dossier)

Hôte 48 kHz, qualité Haute (2×) sauf mention. Toutes les valeurs ci-dessous sont **mesurées** sur les rendus du moteur.

| Mesure | Résultat |
|---|---|
| Rapports des barres accordées (`modes_marimba_vibraphone.csv`, `ratios.csv`) | marimba 1 : 4,0000 : 10,0000 sur toute la table (h/L 0,02 à 0,13) ; C4 rendu : 1 : 4,000 : 4,823 (torsion) : 10,000 : 16,66 ; vibraphone F4 : 1 : 4,000 : 4,48 (torsion) : 9,36 |
| Justesse (3 notes × 3 hauteurs fractionnaires par modèle, `justesse.csv`) | fondamental à ≤ 0,94 cent de la hauteur conçue (marimba), ≤ 0,01 cent (vibraphone), ≤ 0,81 cent partout ; perçue (sommation sous-harmonique) ≤ 0,82 cent |
| Niveaux (vélocité 0,8, `niveaux.csv`) | une note : −16,6 à −13,9 dBFS sur l'étendue de chaque modèle (marimba −14,0 / −14,8 / −15,0 à C2 / C4 / C7 ; vibraphone −14,4 / −14,7 / −15,6 à F3 / F4 / F6) ; accord de 4 notes frappées ensemble ≤ −3,3 dBFS |
| Contact des maillets (`marimba_vibraphone.csv`) | marimba C2 / C4 / C7 à Hardness 0,5 : 1,43 / 0,95 / 0,60 ms ; vibraphone 0,68–0,88 ms ; toujours plus court quand la dureté monte |
| Partiels du marimba à l'attaque (0–100 ms, re fondamental) | 4 f1 : −11 dB (C2), −14 (C3), −18 (C4), −29 (C5) ; 10 f1 : −10, −21, −38 dB : le grave garde son bois, l'aigu est presque pur |
| Tubes | renforcent le fondamental de +10,4 dB (C2) à +2,3 dB (C7) ; T60 du fondamental barre seule → avec tube : C2 3,95 → 2,32 s, C4 1,37 → 0,75 s ; vibraphone F3 20,0 → 11,8 s, F6 4,4 → 3,4 s |
| Moteur (`moteur.csv`) | voir §3 : fondamental 10,4 / 9,0 / 6,9 dB, 4 f1 0,1 dB, vitesse mesurée 1,94 / 4,84 / 8,76 Hz pour 2 / 5 / 9 Hz |
| Pédale | T60 après relâchement 0,33 s (levée) / 7,33 s (enfoncée) ; pédale relâchée pendant la résonance : note éteinte en moins de 0,5 s, indice de clic 0 dB |
| Roulement | 16 et 30 coups en 2 s (nominal 16, 30) ; aucun coup plus dur au-dessus de 15 kHz que la première frappe (−7 / −3,5 dB) |
| Organique (`organique.csv`, `organique.png`) | 8 notes identiques à Life 50 % : écart-type du centroïde 1,1 % (boîte à musique) à 2,9 % (crotales) — marimba 1,41 %, vibraphone 2,52 % —, hauteur 0,09 à 0,11 cent ; à Life 0 : identiques |
| Décroissance (`decroissance.csv`) | T60 mesuré = loi à ±2 % (verres −13 %, crotales −5 % : doublets) ; marimba 1,37 s (loi 1,40), vibraphone 12,7 s (loi 12,8) |
| Clics | voix volées, rampes d'étouffoir, pédale, roulement : indice de clic 0 dB (la même queue coupée net : 32 à 106 dB) |
| Temps réel | 0 allocation (12 modèles × 3000 blocs : notes, relâchements, expression, paramètres, harmonie microtonale) |
| Robustesse | 200 combinaisons aléatoires à 44,1 / 48 / 96 / 192 kHz : sorties finies, crête ≤ 0,80, silence atteint ; valgrind (chemins courts de chaque modèle, maillet, mélange, roulement, expression) : 0 erreur |
| Ombak, grésillement, couplage du handpan, énergie, contact de Hertz | inchangés : 5,46 / 5,42 / 5,32 Hz (réglage 5,5 ; Wear 0) ; seuil d'accélération des capsules ; l'octave du handpan s'épanouit (−2,7 → +0,2 dB) ; décroissance libre sans gain d'énergie ; choc de Hertz à ±1,5 échantillon |

### Processeur (8 notes qui résonnent, refrappées toutes les 0,4 s, 48 kHz hôte, meilleur de 3)

| Cas | natif (`cpu.csv`, g++ -O2) | WebAssembly (`cpu_wasm.csv`, em++ -O3 -msimd128, node 22) |
|---|---|---|
| Marimba | 4,31 % (3,6 à 4,3 % selon les exécutions) | 3,64 % |
| Vibraphone (moteur en marche) | 3,08 % | 3,43 % |
| Gendèr (paires : deux fois plus de modes) | 4,80 % | 4,28 % |
| Autres modèles | 2,1 à 3,3 % | 2,2 à 3,4 % |
| Marimba / vibraphone en Éco (1×) | 1,95 / 1,63 % | 1,90 / 1,85 % |
| Vibraphone 48 modes | 3,14 % (jusqu'à 5,2 % mesuré) | — |
| Mélange parallèle gendèr × crotales | 6,42 % (jusqu'à 8,5 % mesuré) | 5,45 % |

Machine partagée (4 cœurs) : ±20 % d'une exécution à l'autre ; le tableau donne la dernière exécution complète.
Réglages par défaut : sous les 5 % demandés, en natif comme en WebAssembly ; un mélange coûte deux objets par note.
Banc WebAssembly : `tests/engines/lames/bench_lames.cpp` (commande en tête du fichier).

### Reproduire
```bash
cmake --build build --target penombre_test_lames
build/tools/penombre_test_lames            # tout (≈ 15 min) ; quick | mp3 | valgrind | only <test>...
python3 tests/engines/lames/lames_tuned_bars.py   # tables du marimba et du vibraphone (≈ 7 min)
python3 tests/engines/lames/lames_modes.py        # tables des autres barres, tiges, lames
python3 tests/engines/lames/plot_lames.py         # figures
build/tools/penombre_audition lames renders/lames_mp3 mp3   # rendus des presets
```

---

## 8. Rendus (`renders/lames_mp3/`)

- `lames_01_…` à `lames_16_…` : chaque preset seul sur la phrase de l'outil d'audition (moteur complet, effets de voix) ;
- `demo_marimba_range_c2_c7` : le marimba de C2 à C7, puis une gamme qui descend tout l'instrument ;
- `demo_marimba_mallets_soft_medium_hard` : la même phrase avec Hardness 0,1 / 0,5 / 0,9 ;
- `demo_marimba_roll` : accords tenus roulés (Roll 0,25 puis 0,6) ;
- `demo_vibraphone_motor_off_slow_fast_then_pedal_up` : moteur arrêté, 2,5 Hz, 7 Hz (pédale enfoncée), puis pédale levée ;
- `demo_organic_8_notes_life50_then_life0` : C4 au marimba 8 fois à Life 50 %, puis 8 fois à Life 0 ;
- `demo_wear_0_then_100` : la même phrase au vibraphone, instrument neuf puis usé ;
- `demo_toypiano_lullaby`, `demo_gender_ombak`, `demo_handpan_groove`, `demo_blend_kalimba_musicbox_morph`.

Les démonstrations (moteur seul, sans effets) sont amenées à −6 dBFS de crête (gain simple) ; les presets gardent leur
niveau mesuré. Les anciens rendus (noms français, moteur précédent) ont été retirés.

---

## 9. Sources

* Barres creusées, marimba, vibraphone : J. L. Moore, *Acoustics of bar percussion instruments*, thèse, Ohio State
  University (1970) ; I. Bork, « Practical tuning of xylophone bars and resonators », Applied Acoustics 46 (1995) ;
  J. Petrolito, K. A. Legge, « Optimal undercuts for the tuning of percussive beams », JASA 102 (1997) ; A. Chaigne,
  V. Doutaut, « Numerical simulations of xylophones I », JASA 101 (1997) et V. Doutaut, D. Matignon, A. Chaigne, « … II :
  resonator and radiated sound », JASA 104 (1998) ; N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*
  (Springer, 1998), ch. 19 ; T. D. Rossing, *Science of Percussion Instruments* (World Scientific, 2000) ;
  D. Holz, « Acoustically important properties of xylophone-bar materials », Acta Acustica 82 (1996).
* Timoshenko : S. M. Han, H. Benaroya, T. Wei, J. Sound Vib. 225 (1999) ; G. R. Cowper, J. Appl. Mech. 33 (1966).
  Console à masse en bout : P. A. A. Laura, J. L. Pombo, E. A. Susemihl, J. Sound Vib. 37 (1974).
* Contact : H. Hertz (1882) ; K. L. Johnson, *Contact Mechanics* (1985) ; K. H. Hunt, F. R. E. Crossley (1975) ;
  A. Stulov, JASA 97 (1995) ; M. Ducceschi, S. Bilbao, S. Willemsen, S. Serafin, JASA 149 (2021) ; S. Bilbao,
  *Numerical Sound Synthesis* (Wiley, 2009).
* Kalimba : D. Chapman, Canadian Acoustics (2012). Hang / handpan : T. D. Rossing, U. J. Hansen, F. Rohner,
  S. Schärer, ISMA 2007 ; A. Morrison, T. D. Rossing, Physics Today 62(3) (2009). Crotales : B. M. Deutsch,
  C. L. Ramirez, T. R. Moore, JASA 116 (2004). Verres : A. P. French, Am. J. Phys. 51 (1983). Gamelan : mesures BYU
  (K. Gee et coll.), C. McPhee (1966), M. Tenzer (2000). Piano jouet : brevets Schoenhut.

Aucun code tiers n'est repris : tout est écrit à partir de ces publications.

---

## 10. Limites (honnêtes)

* **Rien n'a été écouté.** La couleur du marimba grave (« boisé, chaud, pas boomy ») est réglée par mesure : partiels
  4 f1 et 10 f1 à −10…−14 dB à l'attaque du grave, floraison du tube en 0,2 s, T60 2,3 s à C2 ; à valider à l'oreille.
* **Estimé, non mesuré sur un instrument** : E, ρ et E/G du palissandre ; facteurs de perte ; T60 d'ancrage ; Q des
  tubes, leur charge sur la barre, l'ouverture minimale et le désaccord des disques ; masses et raideurs des maillets ;
  épaisseurs et largeurs des barres ; gradation des maillets du marimba ; profondeurs des variations organiques (réglées
  pour que 8 notes identiques donnent 1–3 % d'écart du centroïde, la cible du cahier des charges).
* **Publié et repris** : les cibles d'accord 1 : 4 : 10 (marimba) et 1 : 4 (vibraphone), l'existence et l'ordre de
  grandeur des effets (floraison et raccourcissement par le tube, trémolo du fondamental par les disques, ordres de
  grandeur des durées de contact).
* Famille de profils à deux termes : elle atteint 1 : 4 : 10 exactement mais ce n'est pas la forme d'une barre réelle
  particulière ; les modes au-delà du 3e en dépendent (17,2 → 16,0 f1). Le grave du marimba est un peu plus long que
  les vraies barres (épaisseur constante de 22 mm).
* Tubes couplés dans un seul sens : pas de dédoublement barre-tube (deux modes couplés) quand le tube est très près de
  la barre ; la charge est un amortissement ajouté. Le disque est une ouverture et un désaccord, pas un calcul acoustique
  de l'orifice.
* Torsion des barres creusées : quotient de Rayleigh avec la forme du mode uniforme (surestime un peu la fréquence).
* Étouffoirs : amortissement modal du premier ordre (les modes dont le nœud est sous l'étouffoir continuent de sonner,
  comme sur l'instrument).
* Étalonnage du niveau : une parabole en octaves par modèle, mesurée sur trois notes ; hors de l'étendue mesurée les
  niveaux suivent la physique. Les maillets autres que « Auto » ne sont pas étalonnés (un maillet de caoutchouc sur un
  glockenspiel aigu est bien plus faible : c'est physique).
* Processeur : mesuré sur une machine partagée (±20 %) ; le gendèr (paires) et le marimba sont les plus près de la
  limite (4,8 et 4,3 % au plus mauvais de la dernière exécution).
* valgrind : `valgrind --show-mismatched-frees=no build/tools/penombre_test_lames valgrind` → 0 erreur (l'option est
  nécessaire parce que le test remplace `operator new` pour compter les allocations).
