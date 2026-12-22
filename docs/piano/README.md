# Piano — modèles physiques de pianos à cordes frappées

Emplacement n° 0 de Pénombre (`kId = "piano"`, `core/src/engines/piano/`). Six instruments calculés de bout en bout,
sans échantillon : **Concert Grand**, **Parlour Grand**, **Upright**, **Felt Upright** (bande de feutre « modérateur »
entre marteaux et cordes, entendue de très près), **Old Upright** (vieux droit fatigué, inégal, légèrement faux) et
**Prepared** (objets glissés entre les cordes, à la manière de Cage).

Chaque note est un **marteau de feutre non linéaire** qui frappe **une à trois cordes raides désaccordées** (guides
d'ondes numériques avec dispersion et pertes dépendant de la fréquence, ajustées à l'inharmonicité et au déclin de
l'instrument, deux polarisations, couplage au chevalet de Weinreich, modulation de tension, modes longitudinaux) ; les
cordes poussent une **table d'harmonie** (modes graves, réponse aiguë diffuse, caisse, couvercle, micros) ;
**étouffoirs** physiques, **pédale forte** et **demi-pédale**, **una corda**, les **autres cordes qui résonnent par
sympathie**, les **bruits de la mécanique**. La couche organique (`core/src/organic/Organic.h`) fait de chaque note une
frappe légèrement différente du même instrument, et de chaque piste un instrument différent.

> Ce moteur a été construit sans pouvoir l'écouter : tout ce qui suit a été réglé et vérifié par des mesures (spectres,
> déclins, hauteurs, temps de contact, niveaux), comparées aux données publiées. Les rendus de `renders/piano_mp3/` sont
> là pour l'écoute.

---

## 1. Première couche (8 commandes) et réglages de détail

| Emplacement | Commande | Rôle |
|---|---|---|
| 1 | **Model** (`model`) | l'instrument |
| 2 | **Touch** (macro `m_touch`) | dureté du feutre, loi de vélocité, bruits de mécanique |
| 3 | **Colour** (macro `m_colour`) | amortissement aigu des cordes, dureté, couvercle, distance (−) |
| 4 | **Felt** (`moderator`) | épaisseur de la bande de feutre (modérateur) |
| 5 | **Pedal** (`pedal`) | pédale forte : 0 = levée, ~50 % = demi-pédale, 100 % = enfoncée |
| 6 | **Resonance** (macro `m_resonance`) | tenue des cordes, sympathie, table, étouffoirs (−) |
| 7 | **Distance** (macro `m_distance`) | distance des micros, largeur (−), mécanique (−), table |
| 8 | **Age** (macro `m_age`) | usure, unissons, mécanique, dureté |

Réglages de détail (identifiants `tN.piano.<id>`, noms affichés en anglais) :

| Section | id | Nom | Plage (défaut) | Effet physique |
|---|---|---|---|---|
| Model | `model` | Model | 6 choix (Concert Grand) | cordes, marteaux, table, caisse, mécanique, étouffoirs |
| Hammer | `hardness` | Hardness | 0–100 % (50) | force du feutre à 1 mm : ×10^(±0,9), exposant ±0,2 |
| | `dynamics` | Dynamics | 0–100 % (50) | loi vélocité → vitesse du marteau v = 0,15 + 5,85·vel^c m/s, c = 1 … 2,2 |
| | `strike` | Strike point | ±100 % (0) | point de frappe ×2^(±0,5) autour de 1/8,2 de la longueur |
| | `moderator` | Felt | 0–100 % (0) | bande de feutre (Felt Upright : toujours présente, le réglage l'épaissit) |
| | `unacorda` | Una corda | 0–100 % (0) | queue : le marteau décalé manque une corde et frappe un feutre moins tassé ; droit : demi-course |
| Strings | `unison` | Unison | 0–100 % (50) | écart d'accord des cordes d'un même chœur (50 % = celui du modèle) |
| | `stiffness` | Stiffness | 0–200 % (100) | inharmonicité B × réglage |
| | `sustain` | Sustain | 0–100 % (50) | toutes les T60 ×3^(±1) (agit sur les notes en cours) |
| | `brightness` | Brightness | 0–100 % (50) | coin des pertes aiguës ×2,5^(±1) (agit sur les notes en cours) |
| | `stretch` | Stretch | 0–200 % (100) | étirement de l'accord (courbe de Railsback) |
| | `phantom` | Phantom | 0–100 % (50) | modes longitudinaux / partiels fantômes (graves) |
| Body | `soundboard` | Soundboard | 0–100 % (50) | modes de la table et réponse aiguë diffuse |
| | `lid` | Lid | 0–100 % (70) | couvercle / panneau avant : brillance (−7 … +3 dB au-dessus de 2,5 kHz) |
| | `distance` | Distance | 0–100 % (35) | micros dans la caisse … au fond de la salle (air, hors-axe, équilibre direct / table) |
| | `width` | Width | 0–100 % (70) | largeur de l'image (graves à gauche, aigus à droite, côté pianiste) |
| Pedal & dampers | `pedal` | Pedal | 0–100 % (0) | position de la pédale forte |
| | `autopedal` | Auto pedal | oui / non (non) | la pédale est relevée puis renfoncée à chaque changement d'accord (`setHarmonyPitches`) ; à 0 % la pédale est enfoncée |
| | `sympathy` | Sympathy | 0–100 % (50) | couplage des cordes libres au chevalet (0 = aucune, 100 % = le double du couplage physique) |
| | `damper` | Dampers | 0–100 % (50) | efficacité des étouffoirs (T60 étouffé ×3^(∓1)) |
| Mechanics | `mechanics` | Mechanics | 0–100 % (40) | chocs de la mécanique et impact rayonné du marteau |
| | `pedalnoise` | Pedal noise | 0–100 % (50) | bruit de pédale (choc, chuintement des étouffoirs) |
| | `relnoise` | Release | 0–100 % (50) | retour de touche, étouffoir qui retombe |
| Prepared | `prep` | Preparation | Bolts, Screws, Rubber, Paper, Mixed (Mixed) | l'objet (Mixed : chaque touche son objet) |
| | `prepamount` | Prep amount | 0–100 % (60) | masse du boulon / de la vis, dureté du caoutchouc, poids du papier |
| | `preppos` | Prep place | 0–100 % (40) | position de l'objet le long de la corde |
| Organic | `life` | Life | 0–100 % (50) | variation de chaque frappe (§7) |
| | `wear` | Wear | 0–100 % (20) | usure de l'instrument (§7) |
| Play | `voices` | Voices | 1–32 (32) | polyphonie (une note rejouée retrouve ses cordes) |

---

## 2. Les instruments (`PianoModels.cpp`)

Toutes les grandeurs sont des fonctions continues de la note (fractionnaire) : une note microtonale reçoit des cordes
interpolées physiquement.

| | Concert Grand | Parlour Grand | Upright | Felt Upright | Old Upright | Prepared |
|---|---|---|---|---|---|---|
| Longueur parlante la1 / do4 / do8 | 2,00 / 0,62 / 0,051 m | 1,40 / 0,60 / 0,050 m | 1,20 / 0,52 / 0,050 m | idem Upright | 1,05 / 0,48 / 0,048 m | idem Parlour |
| B la1 / do4 / do8 | 2,2·10⁻⁴ / 3,6·10⁻⁴ / 2,0·10⁻² | 4,6·10⁻⁴ / 4,0·10⁻⁴ / 2,2·10⁻² | 9,3·10⁻⁴ / 6,1·10⁻⁴ / 2,7·10⁻² | idem | 1,4·10⁻³ / 7,9·10⁻⁴ / 3,6·10⁻² | idem Parlour |
| Cordes par note (1 / 2 / 3 à partir de) | 21 / 29 / 47 | 21 / 28 / 46 | 21 / 27 / 45 | idem | 21 / 26 / 44 | idem Parlour |
| T60 partiel 1 do4 immédiat / rémanent (Wear 0) | 5,5 / 19,3 s | 4,7 / 16,3 s | 4,0 / 13,6 s | idem + feutre | 3,1 / 10,1 s | idem Parlour |
| Marteau la1 / do4 / do8 | 10 / 7,5 / 3,5 g | 9,5 / 7,3 / 3,5 g | 9 / 7 / 3,4 g | idem | 8,5 / 6,5 / 3,3 g (feutre durci) | idem Parlour |
| Étouffoirs jusqu'à | mi6 (88) | ré#6 (87) | ré6 (86) | ré6 | do6 (84) | ré#6 |
| Table : 1er mode, pas, Q | 46 Hz, 21 Hz, 35 | 55 Hz, 23 Hz, 32 | 70 Hz, 26 Hz, 28 | idem | 75 Hz, 28 Hz, 22 | idem Parlour |
| Caisse | ceinture, couvercle | ceinture | cavité arrière 115 Hz, caisse 430 Hz | idem, plus présente | « nasale » 470 Hz et 1,5 kHz | idem Parlour |

**Inharmonicité.** B(n) = exp(lnBt + st (n − 60)) + exp(lnBb + sb (n − 21)) : la somme de deux asymptotes en échelle
log (chevalet des aigus, chevalet des basses), forme paramétrique de Rigaud, David & Daudet (2013). Les paramètres
sont choisis pour passer par les valeurs de référence du §10.1. Pour une corde lisse, B = π³ E d⁴ / (64 T L²)
(Fletcher 1964) : avec d = 1,02 mm, L = 0,62 m, T = 760 N (do4 d'un grand de concert), B = 3,6·10⁻⁴.

**Impédance.** Z = T / (2 L f0) par corde (16 kg/s au la1 du grand, 2,3 kg/s au do4, 1,6 kg/s au do8).

---

## 3. La corde : quatre guides d'ondes en un (`PianoVoice.*`)

Une voix (une touche) est un vecteur de 4 « voies » traitées ensemble (SSE, NEON, simd128) : jusqu'à trois cordes de
l'unisson en polarisation verticale, et la **polarisation horizontale** de la première corde. Chaque voie est une
boucle de deux lignes à retard coupée au point de frappe :

```
 sillet (−1) ── [segment du sillet, aller-retour Ln] ── MARTEAU ── ( [segment Lm] ── OBJET ── )
     ── [segment du chevalet Lb] ── CHEVALET (commun aux voies) ── dispersion (M passe-tout du 1er ordre)
     ── pertes (un pôle) ── retard fractionnaire (Thiran 1er ordre) ── retour au marteau
```

**Partiels cibles** (corde raide, Fletcher 1964) : f_k = k f1 √((1 + B k²) / (1 + B)), f1 = fréquence du partiel 1.
La boucle doit avoir une phase de 2πk aux fréquences f_k, soit un retard de phase τ(ω_k) = 2πk / ω_k échantillons.

**Dispersion** (Van Duyne & Smith 1994 ; Rauhala & Välimäki 2006). M passe-tout identiques (a + z⁻¹)/(1 + a z⁻¹),
a ∈ (−1, 0] : leur retard décroît avec la fréquence comme celui d'une corde raide. À chaque note, un ajustement :
- les partiels utiles : les 24 premiers sous 6 kHz (au moins les 3 premiers dans l'aigu) ;
- le nombre d'étages suit la quantité de dispersion à reproduire, X = 866 B K² cents (écart du dernier partiel à
  l'harmonique) : M = ⌈X / 6⌉, borné à 32 (Haute) ou 10 (Éco) et par la place disponible dans la boucle (chaque étage
  coûte au moins un échantillon de retard) ; dans l'aigu (≤ 6 partiels) le nombre d'étages est aussi cherché ;
- a minimise Σ (1/k) e_k² / Σ(1/k) + ¼ max e_k² (e_k : erreur du partiel k en cents, partiel 1 exact), par
  section dorée (32 itérations, ≈ 20 µs) ;
- la boucle est ensuite fermée exactement : longueur entière Lb + fraction (Thiran) pour que le partiel 1 de chaque
  voie tombe sur sa cible, en comptant la phase des pertes, de la dispersion et du chevalet.

Une première version (au plus 16 étages, un coefficient par registre) laissait jusqu'à 35 cents d'erreur sur les partiels 10–15 des basses de
droit : l'étude (scripts du dossier de travail) a montré que la cascade à coefficient unique est quasi optimale à
nombre d'étages donné (deux coefficients différents convergent vers le même) et que c'est le **budget de phase** qui
limite ; d'où la règle ci-dessus.

**Pertes** (Välimäki et al. 1996 ; Bank 2006). Filtre à un pôle H = g (1 + a₁)/(1 + a₁ z⁻¹) ajusté à deux T60 : celui
du partiel 1 et celui d'un partiel aigu (fh = 6 f1, au plus 0,3 fs), T60(f) = T60₁ (1 + (f1/fc)²) / (1 + (f/fc)²), fc =
coin des pertes aiguës du registre (700 Hz au la1, 1,8 kHz au do4, 5 kHz au do8 pour le grand). Les pertes par
période croissent ainsi en ω², comme le terme b₃ de Chaigne & Askenfelt (1994).

**Chevalet, double déclin** (Weinreich 1977). Le chevalet est une admittance commune : la vitesse du chevalet vaut
v_b = c_V · LP(Σ a_k) (cordes verticales) + c_X a_H, et chaque voie se réfléchit en r_k = v_b − a_k. Le mode
symétrique (cordes en phase) perd κ = 1 − exp(−(σ_P − σ_A)/f1) par aller-retour (σ = 6,91 / T60) : la constante de
couplage c_V = κ/N donne directement l'impédance du chevalet, R_b/Z = 2N/κ − N ≈ 1300 au do4 (valeur physique :
1000–3000). Les modes antisymétriques des cordes légèrement désaccordées ne perdent presque rien au chevalet : son
immédiat puis son rémanent, battements. La polarisation horizontale (excitée à 8–14 % par l'obliquité du marteau,
couplée faiblement : c_H = 0,12 κ, et croisée c_X) porte le son rémanent des notes à une corde.

**Force sur le chevalet** (sortie de la voix) : F = Z Σ (a_k − r_k) (+ 0,5 × la part horizontale).

**Modulation de tension** (glissement de hauteur). La déformation moyenne de la corde est ⟨v²⟩/c² (carré moyen des
ondes de vitesse de la boucle, c = 2 L f1) ; ΔT/T = (c_L/c_T)² · ⟨v²⟩/c², Δf/f = ΔT/(2T) ; appliqué au retard
fractionnaire à chaque bloc, autour du réglage exact. Mesuré : +3,3 cents au do4 frappé ff à 50 ms, +1 cent à 0,6 s,
0,4 cent à vélocité 0,5 (§10.3).

**Partiels fantômes** (Bank & Sujbert 2005). Le carré de la force (∝ pente) au chevalet excite le premier mode
longitudinal (f_L = r_L f1, r_L = c_L/c_T = 11 pour les cordes filées des basses … 15 pour l'acier) : sommes de
fréquences des partiels, rugosité des basses du grand en ff (∝ vel²) ; jusqu'au do4.

---

## 4. Marteau, étouffoirs, modérateur, préparations

**Marteau.** Une masse m_H lancée à v = 0,15 + 5,85 vel^c m/s sur un ressort de feutre non linéaire avec hystérésis
de Hunt–Crossley : F = K u^p (1 + λ du/dt), u = compression (Chaigne & Askenfelt 1994 ; Stulov 1995 pour l'ordre de
grandeur des exposants et l'hystérésis ; p = 2,5 dans les basses, 3,0 au médium, 3,6 dans l'aigu ; F(1 mm) = 25, 60,
900 N ; λ = 0,25 s/m). Chaque corde a sa compression : à chaque échantillon, u + (T/2Z) F(u) = c (c : compression si la
corde ne cédait pas) est résolu par Newton protégé (≤ 6 itérations) ; la corde reçoit F/(2Z) dans les deux sens, le
marteau ralentit (Euler symplectique). Les réflexions sur le sillet, qui reviennent pendant le contact, donnent les
impulsions à plusieurs bosses publiées (Askenfelt & Jansson 1990 ; Hall 1987) : voir `marteau.png`. Le marteau peut
retrouver une corde qui vibre encore, rebondir, frapper deux fois dans l'aigu. Les cordes d'un unisson ne sont jamais
exactement au même niveau (±20 µm, plus avec l'usure) ni sous le même sillon de feutre (±8 %).

**Étouffoirs.** Un feutre unilatéral qui descend sur la corde (10 à 40 ms, plus lent dans les basses) : amortisseur
k_d (fixé par le T60 étouffé du registre, 0,25 s au do4 ×2 par octave vers le grave), progressif sur les premiers
0,05 mm de compression ; tant qu'il ne touche que les crêtes de la vibration il « grésille » (bruit corde–étouffoir).
**Demi-pédale** : le feutre reste à une hauteur qui ne rogne que les grandes amplitudes (une note forte est ramenée à
mezzo puis sonne librement), la basse un peu plus libre que l'aigu. Les notes au-dessus de la dernière touche à
étouffoir sonnent jusqu'à leur fin.

**Modérateur (Felt Upright).** La bande de feutre en série avec le marteau : raideur ×(1 + 2,5 e)^(−p), hystérésis
×(1 + 3 e), masse +0,6 g × e (e = épaisseur : 0,45 au repos du modèle … 1). La bande reste posée sur les cordes :
déclin supplémentaire de 4 à 14 dB/s × e et pertes aiguës plus fortes. Contact 4–6 ms au do4 piano (2,8 ms pour le
grand), centroïde 30 % plus bas, impact rayonné plus grave (≈ 800 Hz), mécanique plus présente (micros dans la caisse).

**Préparations** (jonction de diffusion dans la corde, entre le marteau et le chevalet) :
- *Bolts* : une masse de 6 à 40 g partagée par deux cordes (Euler implicite m dv/dt = 2Z Σ(v⁺+v⁻) − 2Z|S| v) : la
  corde est coupée en deux aux hautes fréquences, partiels inharmoniques de gong ;
- *Screws* : masse plus légère et une pièce lâche (rondelle, écrou) qui bat dans un jeu de 40 µm (contacts de Hertz)
  : cliquetis ;
- *Rubber* : coin de caoutchouc amortisseur + ressort sur toutes les cordes : choc sourd, fantôme de hauteur ;
- *Paper* : feuille légère posée sur les cordes, contact unilatéral (Hertz 1,5) : bourdonnement ;
- *Mixed* : « table de Cage », chaque touche son objet, sa masse, sa place (fixés pour l'instance).

---

## 5. Table d'harmonie, caisse et micros (`PianoBody.*`)

La force de chaque touche entre dans la table à sa place le long du chevalet (4 zones, des basses aux aigus). On entend :
- le **rayonnement direct** près du chevalet : passe-haut de rayonnement (32–58 Hz), résonances de caisse / cavité
  arrière (droits) ou de ceinture (queues), couvercle (étagère à 2,5 kHz), air et hors-axe (passe-bas 19 kHz × 0,3^distance),
  panoramique le long du clavier ;
- les **modes graves de la table** : 32 résonateurs (16 en Éco) du 1er mode (46–75 Hz) avec l'espacement d'une plaque
  orthotrope nervurée, Q 22–35, poids d'entrée par zone (formes modales) et de sortie par micro (deux points : stéréo
  naturelle) — **chaque instance a sa table** (graine de la piste) ;
- la **réponse aiguë diffuse** : un réseau de 6 retards (0,4–2,3 ms, Householder) au T60 court (55–90 ms à 1 kHz,
  plus court au-dessus), décorrélé gauche / droite ;
- l'**impact du marteau** rayonné directement (dérivée de la force, bande 0,8–2,2 kHz) et la **mécanique**.

La distance déplace l'équilibre du direct et de la mécanique (près, dans la caisse) vers la table et la caisse (loin).
Les filtres sont des SVF TPT (Simper) dont les coefficients peuvent bouger à chaque bloc sans transitoire.

---

## 6. Résonance sympathique (`PianoSympathetic.*`)

Une corde par touche (88, la1–do8 ; Éco : une sur deux) et, pour les queues, 22 segments duplex, accordée comme les voix (étirement, erreurs de la touche,
gamme microtonale en cours), excitée par la vitesse du chevalet que produisent les notes jouées (force / impédance du
chevalet), et qui repousse le chevalet dans la zone de sa touche. Elle ne vibre que libérée de son étouffoir : pédale
(demi-pédale : en partie, la basse plus que l'aigu), touches aiguës sans étouffoir, touches tenues sans être jouées.
Les touches jouées par une voix sont muettes ici (la voix *est* cette corde). Les cordes au repos ne coûtent rien.
Mesuré : +4 dB d'énergie dans les 3 s qui suivent un accord piqué pédale enfoncée (grand), +3 dB (droit).

**Échelle duplex** (queues) : les segments arrière des cordes aiguës, entre chevalet et pointes d'accroche, ne sont
jamais étouffés ; 22 segments (touches 64 à 106, une sur deux), accordés une octave et une quinte au-dessus de leur
touche (±15 cents : c'est la géométrie qui les accorde, pas l'accordeur), T60 moitié de celui d'une corde de même
hauteur : un léger scintillement sous l'aigu des pianos à queue.

**Accords microtonaux** : `setHarmonyPitches` donne la gamme en hauteurs fractionnaires et la période ; chaque corde
proche (≤ ½ demi-ton) d'un degré de la gamme (à toutes les périodes) est accordée exactement sur ce degré, en 50 ms. En
12-TET rien ne bouge. Les notes jouées, elles, arrivent déjà en hauteur fractionnaire et sont exactes (§10.2).

---

## 7. La couche organique

| Source (`Organic.h`) | Ce qu'elle devient |
|---|---|
| `NoteVariation.velocity` | vitesse du marteau (σ 3 % à Life 50 %) |
| `.hardness` | raideur du feutre ×10^(0,7 · écart) |
| `.position` | point de frappe ×(1 + 0,7 écart) et part de polarisation horizontale |
| `.delay` | instant d'arrivée du marteau (0–4 ms) |
| `.spread` | écart d'accord de l'unisson de cette frappe |
| `.decay` | T60 de la note |
| `.noise` | niveau des bruits de mécanique de la note |
| `.pitchCents` | ×0,25 seulement : la hauteur d'une corde ne change pas d'une frappe à l'autre (le glissement de tension, lui, dépend de la force) |
| `.seed` | graine des bruits de la note (fixe à Life 0 : notes identiques) |
| `keyCents` | erreur d'accord de la touche |
| `keySpread` | dispersion de l'unisson de la touche |
| `keyBrightness` | voicing inégal des marteaux (×10^(2,5 · écart)) |
| `keyDecay` | tenue de la touche |
| `keyGauss` | niveau et sillon de chaque corde sous le marteau, objet de la table de Cage, part horizontale |
| `memory` (lue avant `note()`) | feutre tassé par des frappes répétées (+8 % de raideur par unité) ; la corde qui vibre encore est simplement refrappée (même voix, mêmes cordes) |
| **Wear** (+ usure propre du modèle : 0 à 0,55) | unissons et polarisations plus écartés (faux battements), feutre durci, pertes accrues (table qui a perdu sa bombe), étouffoirs qui fuient, mécanique plus bruyante, cordes moins bien nivelées |

Mesuré (§10.6) : 8 frappes identiques donnent 8 notes différentes du même instrument (centroïde σ 2,8 % / 2,2 %,
hauteur σ 0,04 cent à Life 50 %) ; à Life 0 elles sont identiques à −127 dB près.

---

## 8. Accord

Étirement de type Railsback (Railsback 1938 ; Martin & Ward 1961) : d(n) = 1,21 (e^((n−69)/12) − 1) cents au-dessus du
la4, −0,56 (e^((69−n)/12) − 1) en dessous (−30 cents au la1, +30 au do8), ×0,85 (grand de concert) … ×1,3 (vieux droit,
plus inharmonique), × réglage *Stretch*. La cible du **partiel 1** de chaque note est ET + étirement + erreur de la
touche (Organic). Les notes fractionnaires (accordages microtonaux) sont exactes : la boucle est calculée pour la
fréquence demandée, toutes les grandeurs physiques étant interpolées.

---

## 9. Presets

| Nom | Catégorie | Description | Effets de voix |
|---|---|---|---|
| Lullaby Felt | Felt | droit à feutre de tout près, attaques douces, souffle de la mécanique | Tape 18 %, Wood Room 18 % |
| Night Felt | Felt | bande épaisse, micros dans la caisse : piano étouffé pour pièces de nuit et boucles | Tape 30 %, Chamber 20 % |
| Felt Halo | Felt | feutre sous la pédale, l'harmonie qui rayonne | Halo 20 %, Cloud 24 % (6 s) |
| Practice Room | Felt | quelqu'un qui joue doucement dans la pièce d'à côté | Wood Room 22 % (0,9 s) |
| Concert Grand | Grand | grand de concert, couvercle ouvert, à quelques mètres | Hall 18 % |
| Tintinnabuli | Grand | pédale changée à chaque harmonie, sympathie des cordes ouvertes, acoustique d'église | Hall 26 % (4,2 s) |
| Una Corda | Grand | la petite pédale : un grand voilé et chantant | Chamber 20 % |
| Distant Grand | Grand | du fond d'une salle vide | Hall 32 % |
| Studio Grand | Grand | proche, clair, couvercle grand ouvert, pour motifs et arpèges | Plate 14 % |
| Parlour Evening | Grand | petit queue dans un salon | Wood Room 20 % |
| Dark Upright | Upright | droit de studio pris de dos, sombre, boisé, mécanique audible : pour les boucles | Tape 22 %, Chamber 15 % |
| Old Upright | Upright | vieux droit fatigué, marteaux inégaux, unissons errants | Dust 20 %, Wood Room 18 % |
| Honky Parlour | Upright | le piano faux du fond de la salle | Spring 14 % |
| Gamelan Bolts | Prepared | boulons : cloches inharmoniques sur un piano étouffé | Chamber 22 % |
| Cage Table | Prepared | chaque touche préparée différemment | Wood Room 18 % |
| Paper Buzz | Prepared | papier tissé dans les cordes : bourdonnements | Dust 15 %, Wood Room 16 % |

Les effets de voix (`vfx.*`) sont construits en parallèle : leurs valeurs ont été choisies prudentes et n'ont pas pu
être écoutées ; les rendus ci-dessous sont **sans** effets.

---

## 10. Mesures

Toutes produites par `build/tools/penombre_test_piano` (48 kHz, blocs de 32 échantillons) ; tables dans ce dossier,
figures par `tests/engines/piano/plot_piano.py`.

### 10.1 Inharmonicité — `inharmonicite.csv`, `partiels.csv`, `inharmonicite.png`

B **mesuré sur le son** (régression de (f_k/k)² = F²(1 + B k²) sur les partiels à moins de −50 dB du plus fort), Life 0,
Wear 0, unissons à 0, comparé aux **valeurs de référence** (valeurs centrales lues sur les courbes publiées : Young
1952 ; Fletcher, Blackham & Stratton 1962 ; Conklin 1996 ; ajustements à deux asymptotes de Rigaud et al. 2013 —
lecture à ±20 % environ ; les publications n'ont pas pu être consultées pendant ce travail, réseau fermé : ce sont des
ordres de grandeur sûrs plutôt que des valeurs exactes d'un instrument donné).

| Note | Grand : réf. | mesuré | écart | Droit : réf. | mesuré | écart |
|---|---|---|---|---|---|---|
| la1 (21) | 2,2·10⁻⁴ | 2,10·10⁻⁴ | −4,7 % | 8,0·10⁻⁴ | 9,07·10⁻⁴ | +13,4 % |
| la2 (33) | 1,2·10⁻⁴ | 1,14·10⁻⁴ | −5,3 % | 4,0·10⁻⁴ | 4,11·10⁻⁴ | +2,7 % |
| la3 (45) | 1,3·10⁻⁴ | 1,25·10⁻⁴ | −3,6 % | 3,0·10⁻⁴ | 3,17·10⁻⁴ | +5,6 % |
| do4 (60) | 3,5·10⁻⁴ | 3,82·10⁻⁴ | +9,3 % | 6,0·10⁻⁴ | 6,30·10⁻⁴ | +5,0 % |
| do5 (72) | 9,0·10⁻⁴ | 9,87·10⁻⁴ | +9,6 % | 1,4·10⁻³ | 1,52·10⁻³ | +8,6 % |
| do6 (84) | 2,5·10⁻³ | 2,65·10⁻³ | +6,1 % | 3,8·10⁻³ | 3,89·10⁻³ | +2,5 % |
| do7 (96) | 7,0·10⁻³ | 6,91·10⁻³ | −1,4 % | 1,0·10⁻² | 9,87·10⁻³ | −1,3 % |
| do8 (108), 48 kHz | 2,0·10⁻² | 1,85·10⁻² | −7,6 % | 2,8·10⁻² | 3,48·10⁻² | **+24 %** |
| do8 (108), 96 kHz | | 1,97·10⁻² | −1,3 % | | 2,65·10⁻² | −5,2 % |

Toutes les notes sont dans ±15 % des références, sauf le do8 du droit à 48 kHz : sa boucle ne fait que 11 échantillons
et laisse trop peu de place au filtre de dispersion (son partiel 2, à 8,6 kHz et −21 dB, est 19 cents trop haut) ; à
96 kHz il est à −5 %. Écart aux partiels cibles (partiels utiles) : ≤ 7 cents dans les basses du grand, ≤ 4,4 au
médium, ≤ 1,8 au-dessus de do5 ; jusqu'à 10 cents (partiels 14–25) au la1 du droit (B ≈ 10⁻³).

### 10.2 Justesse — `justesse.csv`, `justesse.png`

Partiel 1 mesuré (pic spectral, après le glissement d'attaque) contre la cible (ET + étirement + erreur de touche),
y compris des notes fractionnaires (33,25 ; 47,5 ; 60,37 ; 71,86 ; 83,14 ; 99,5) : **erreur maximale 0,44 cent** sur 72
notes (grand, droit, droit à feutre ; corde seule). Le vieux droit sépare volontairement ses polarisations de 1 à 3
cents (faux battements) : son pic peut tomber entre les deux (1,3 cent au pire). Avec l'unisson (centroïde du partiel
battant) : ≤ 0,7 cent.

### 10.3 Glissement de hauteur — `glissement.csv`, `glissement.png`

| Note, vélocité | 50 ms | 150 ms | 300 ms | 600 ms | 1 s |
|---|---|---|---|---|---|
| la2 (33), 1,0 | +1,5 c | +1,2 c | +1,0 c | +0,7 c | +0,4 c |
| do4 (60), 1,0 | +3,3 c | +2,9 c | +2,1 c | +1,0 c | +0,4 c |
| do4 (60), 0,5 | +0,4 c | +0,3 c | +0,2 c | +0,1 c | 0,0 c |
| do6 (84), 1,0 | +3,0 c | +1,6 c | +0,6 c | +0,1 c | 0,0 c |

### 10.4 Déclin et double déclin — `decroissance.csv`, `decroissance.png`

Pente du partiel 1 au début (son immédiat) et à la fin (son rémanent), touche tenue, Life 0 :

| Note (cordes) | Grand : immédiat / rémanent | cible | Droit | Droit à feutre |
|---|---|---|---|---|
| do1 24 (1) | 13,8 / 30,5 s | 11,6 / 35 s | 7,7 / 19,1 s | 7,2 / 6,6 s |
| do2 36 (2) | 10,6 / 27,2 s | 9,8 / 30,7 s | 6,1 / 16,8 s | 5,5 / 13,5 s |
| do3 48 (3) | 7,5 / 22,9 s | 7,4 / 25,4 s | 5,1 / 15,4 s | 4,6 / 12,2 s |
| do4 60 (3) | 5,2 / 16,1 s | 5,4 / 19 s | 3,7 / 10,6 s | 3,4 / 8,6 s |
| do5 72 (3) | 3,2 / 11,2 s | 3,5 / 12,2 s | 2,1 / 5,3 s | 1,8 / 5,8 s |
| do6 84 (3) | 1,8 / 4,9 s | 2,1 / 6,7 s | 1,0 / 4,0 s | 0,9 / 4,4 s |
| do7 96 (3) | 0,9 / 3,1 s | 1,1 / 3,3 s | 0,5 / 1,8 s | 0,5 / 1,5 s |

Ordres de grandeur publiés (Martin 1947 ; Weinreich 1977 ; Bank 2006) : son immédiat de ~3 dB/s dans les basses à
plus de 50 dB/s dans l'aigu, son rémanent 2 à 5 fois plus lent. **Double déclin visible sur toutes les notes** (rapport
2,2 à 4,9), y compris à une corde (polarisation horizontale). Le feutre raccourcit le rémanent (au do1, la note faible
atteint −120 dBFS dans la fenêtre d'analyse).

### 10.5 Vélocité, contact, brillance — `velocite.csv`, `marteau.csv`, `velocite.png`, `marteau.png`

| Grand | vélocité 0,15 | 0,3 | 0,5 | 0,7 | 1,0 |
|---|---|---|---|---|---|
| do2 : contact / centroïde | 4,6 ms / 252 Hz | 4,0 / 346 | 3,7 / 477 | 3,5 / 618 | 3,2 ms / 816 Hz |
| do4 | 3,6 ms / 359 Hz | 2,8 / 507 | 2,4 / 690 | 2,2 / 846 | 2,0 ms / 1047 Hz |
| do6 | 2,3 ms / 1000 Hz | 1,6 / 1316 | 1,3 / 1529 | 1,2 / 1857 | 1,0 ms / 2435 Hz |
| do7 | 1,8 ms / 1328 Hz | 1,2 / 2038 | 0,9 / 2486 | 0,8 / 2505 | 0,6 ms / 2701 Hz |

Publié (Askenfelt & Jansson 1990/1991 ; Hall 1987) : ~4 ms dans les basses à moins de 1 ms dans l'aigu, plus court quand
on frappe fort. Le centroïde monte avec la vélocité partout (+224 % au do2 de pp à ff). Force de crête au do4 : 10 N
(vélocité 0,3) à 49 N (0,8). Droit à feutre au do4 : 5,7 → 1,9 ms, centroïde 283 → 656 Hz (30 % plus sombre).

### 10.6 Organique — `organique.csv`, `organique.png`

8 frappes identiques (do4, vélocité 0,7) :

| | Life 0 | Life 50 % | Life 100 % |
|---|---|---|---|
| Grand : σ centroïde / σ hauteur / σ crête | 0 / 0 / 0 (−127 dB entre les notes) | **2,8 % / 0,04 c / 0,65 dB** | 5,7 % / 0,09 c / 1,3 dB |
| Droit à feutre | 0 / 0 / 0 (−128 dB) | **2,2 % / 0,04 c / 0,74 dB** | 4,4 % / 0,07 c / 1,5 dB |

### 10.7 Niveaux — `niveaux.csv`, `niveaux.png`

Une note seule à vélocité 0,8 (paramètres par défaut) : crête −15 dBFS ± 2,0 dB sur tout le clavier, pour les six
modèles (calibration par registre, `tests/engines/piano` mode `calib`). Accords de 8 notes, pédale enfoncée : −2 à −5 dBFS
à vélocité 0,8 ; à 1,0 le limiteur de sécurité (−1 dBFS) n'est atteint que par les droits.

### 10.8 Équilibre — `equilibre.csv`

Bruits de mécanique (crête, relative à la note, do4 vélocité 0,6) : Concert Grand −37 dB, Dark Upright −27 dB, Old
Upright −23 dB, Lullaby Felt −21 dB. Résonance de pédale : +4,1 dB (grand), +3,2 dB (droit).

### 10.9 Robustesse

- **Clics** (énergie > 15 kHz par trame de 1 ms rapportée à la médiane voisine, plancher d'audibilité −80 dBFS) : vol de
  voix, relâchement (do4, la1, accord), pédale levée / enfoncée / demi, sauts de 12 paramètres pendant que des notes
  sonnent (dont le modèle) : **0 dB partout** ; contrôle du détecteur (la même queue coupée net) : 65 à 78 dB.
- **Fuzz** : 120 essais (paramètres, notes, pédales, harmonie microtonale aléatoires, 44,1 / 48 / 96 / 192 kHz) :
  toujours fini, crête ≤ −1 dBFS, |DC| ≤ 3·10⁻⁴, retour au silence complet.
- **Temps réel** : 0 allocation dans `setParams`, `noteOn`, `noteOff`, `process`, `setHarmonyPitches` (6 s de jeu,
  changements de modèle, de pédale, d'harmonie).

### 10.10 Coût — `cpu.csv`, `cpu_wasm.csv`, `cpu.png`

48 kHz, meilleur de 3, machine partagée (charge ≈ 4 sur 4 cœurs : valeurs à ±15 %) :

| Cas | Natif Haute | Natif Éco | WebAssembly (node, simd128) Haute | Éco |
|---|---|---|---|---|
| 8 notes tenues (21 cordes) + table + pédale (88 cordes libres + 22 segments duplex) | **2,7 %** | 2,0 % | 4,5 % | 3,5 % |
| idem sans pédale | 2,2 % | | 3,5 % | |
| Droit à feutre, pédale | 3,3 % | | 5,2 % | |
| Préparé, pédale | 3,9 % | | 5,6 % | |
| 32 notes, pédale | 5,6 % | 4,0 % | 8,0 % | 6,2 % |

Mémoire : ≈ 100 ko par instance plus les lignes à retard de 40 voix (128 ko par voix à 48 kHz, notes jusqu'à 13 Hz) : ≈ 5 Mo par instance à 48 kHz, 20 Mo à 192 kHz. Pas de suréchantillonnage (le contact
le plus court dure > 25 échantillons à 44,1 kHz).

---

## 11. Rendus — `renders/piano_mp3/`

Moteur seul, sans les effets de voix (en cours de construction), 48 kHz → MP3 192 kb/s. Matériau original.

- `piano_<preset>.mp3` : chaque preset sur une phrase de 15 à 22 s dans son style (berceuse en arpèges, chorale à deux
  voix façon tintinnabuli, arpèges réguliers, boucle répétitive, valse, motifs imbriqués pentatoniques), pédale
  automatique aux changements d'accord ;
- `demo_velocity_concert.mp3`, `demo_velocity_felt.mp3` : échelle de vélocités (do4 puis do2) ;
- `demo_repeated_life0.mp3`, `demo_repeated_life60.mp3` : la même note 8 fois, identique puis vivante ;
- `demo_pedal.mp3` : accord piqué sans puis avec pédale, accord tenu sans le jouer qui répond à des basses piquées
  (harmoniques sympathiques), demi-pédale qui rogne un accord fort ;
- `demo_una_corda.mp3` : la même berceuse sans puis avec la petite pédale ;
- `demo_prepared.mp3` : marche chromatique dans la table de Cage, puis les quatre objets sur les mêmes notes ;
- `demo_models.mp3` : les six instruments sur la même phrase ;
- `demo_wear.mp3` : le vieux droit à 0, 50 et 100 % d'usure.

---

## 12. Limites (honnêtement)

- **Pas d'écoute** : le réglage repose sur des mesures et la littérature. L'équilibre du timbre (brillance de l'aigu,
  niveau des bruits, quantité de résonance) est plausible, pas validé à l'oreille. Les valeurs de référence citées
  sont des lectures de courbes de mémoire (les articles n'étaient pas accessibles pendant ce travail).
- Aigu extrême à 44,1/48 kHz : la boucle du do8 est trop courte pour une dispersion exacte (partiel 2 jusqu'à 19 cents
  trop haut sur le droit) ; exact à 96 kHz.
- Dispersion par cascade de passe-tout identiques : partiels au-delà du 15ᵉ de la basse des droits à ±10–25 cents.
- La table d'harmonie est synthétique (modes + réseau diffus), pas mesurée ; l'échelle duplex est simplifiée (segments
  simples, accord fixe) ; pas de vibration du manche du marteau, pas de bruit du doigt sur la touche (« touch precursor »).
- Dans l'aigu le contact se termine avec les réflexions du sillet : le feutre du modérateur y assombrit moins que dans
  le médium.
- Les cordes sympathiques sont des cordes simples (pas d'unisson, pas de dispersion) ; avec un accordage non 12-TET, seules
  les cordes proches d'un degré de la gamme courante sont réaccordées.
- `Stiffness`, `Stretch`, `Unison` et le point de frappe s'appliquent aux nouvelles notes (une corde ne change pas de
  longueur pendant qu'elle sonne) ; `Sustain` et `Brightness` agissent aussi sur les notes en cours.
- Rendus sans effets de voix.

---

## 13. Sources

- H. Fletcher, « Normal vibration frequencies of a stiff piano string », JASA 36 (1964) ; H. Fletcher, E. D. Blackham,
  R. Stratton, « Quality of piano tones », JASA 34 (1962).
- R. W. Young, « Inharmonicity of plain wire piano strings », JASA 24 (1952).
- H. A. Conklin, « Design and tone in the mechanoacoustic piano », parties I–III, JASA 99/100 (1996) ; « Generation
  of partials due to nonlinear mixing in a stringed instrument », JASA 105 (1999).
- F. Rigaud, B. David, L. Daudet, « A parametric model and estimation techniques for the inharmonicity and tuning of the
  piano », JASA 133 (2013).
- O. L. Railsback, « Scale temperament as applied to piano tuning », JASA 9 (1938) ; D. W. Martin, W. D. Ward,
  « Subjective evaluation of musical scale temperament in pianos », JASA 33 (1961).
- G. Weinreich, « Coupled piano strings », JASA 62 (1977).
- A. Chaigne, A. Askenfelt, « Numerical simulations of piano strings I & II », JASA 95 (1994).
- A. Stulov, « Hysteretic model of the grand piano hammer felt », JASA 97 (1995).
- K. H. Hunt, F. R. E. Crossley, « Coefficient of restitution interpreted as damping in vibroimpact », J. Appl. Mech. 42 (1975).
- A. Askenfelt, E. V. Jansson, « From touch to string vibrations I–III », JASA 88 (1990), 90 (1991), 93 (1993).
- D. E. Hall, « Piano string excitation » I–VI, JASA (1986–1992).
- D. W. Martin, « Decay rates of piano tones », JASA 19 (1947).
- B. Bank, *Physics-based sound synthesis of the piano*, mémoire, TKK (2000) ; *Physics-based sound synthesis of string
  instruments including geometric nonlinearities*, thèse, BME (2006) ; B. Bank, L. Sujbert, « Generation of longitudinal
  vibrations in piano strings: from physics to sound synthesis », JASA 117 (2005).
- J. Chabassier, A. Chaigne, P. Joly, « Modeling and simulation of a grand piano », JASA 134 (2013).
- S. A. Van Duyne, J. O. Smith, « A simplified approach to modeling dispersion caused by stiffness in strings and
  plates », ICMC (1994) ; J. Rauhala, V. Välimäki, « Tunable dispersion filter design for piano synthesis », IEEE SPL 13
  (2006) ; J. S. Abel, J. O. Smith, « Robust design of very high-order allpass dispersion filters », DAFx (2006).
- V. Välimäki, J. Huopaniemi, M. Karjalainen, Z. Jánosy, « Physical modeling of plucked string instruments with
  application to real-time sound synthesis », JAES 44 (1996) ; T. Tolonen, V. Välimäki, M. Karjalainen, « Modeling of
  tension modulation nonlinearity in plucked strings », IEEE TSAP 8 (2000).
- J. O. Smith, *Physical Audio Signal Processing* (CCRMA, 2010) : guides d'ondes, cordes couplées au chevalet.
- A. Simper, « Linear trapezoidal integrated state variable filter » (Cytomic, 2013).
- N. H. Fletcher, T. D. Rossing, *The Physics of Musical Instruments*, 2ᵉ éd., Springer (1998), ch. 12.

Aucun code tiers : tout est écrit d'après les articles.

---

## 14. Fichiers et commandes

- Moteur : `core/src/engines/piano/` — `Piano.*` (paramètres, voix, pédales, organique), `PianoVoice.*` (corde,
  marteau, étouffoir, préparations), `PianoModels.*` (données des instruments), `PianoBody.*` (table, caisse, micros),
  `PianoSympathetic.*`, `PianoMechanics.*`, `PianoPresets.cpp`, `Simd4.h`.
- Tests et mesures : `ninja -C build penombre_test_piano && build/tools/penombre_test_piano` (depuis la racine ; ≈ 1 min ;
  `quick`, `only <test>…`, `calib`, `renders`, `probe`) ; `PIANO_WAV_DIR` choisit le dossier des WAV.
- Figures : `python3 tests/engines/piano/plot_piano.py [dossier_wav]`.
- WebAssembly : voir l'en-tête de `tests/engines/piano/bench_piano.cpp`.
