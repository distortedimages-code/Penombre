# Electric — pianos électriques, orgue à roues phoniques, Ondes

Emplacement 6 du choix « Engine » (`core/src/engines/electric/`, `kId "electric"`, nom « Electric »). Cinq instruments,
chacun modélisé physiquement, tous branchés sur la couche organique commune (`organic/Organic.h`) : chaque note est
très légèrement différente, chaque instance (piste) est un instrument différent, réglé inégalement comme un vrai.

| Modèle (`model`) | Instrument | Fichiers |
|---|---|---|
| 0 Tine Piano | marteau à embout néoprène, lame d’acier (tine) soudée à une barre accordée, capteur électromagnétique, étouffoir | `TineVoice.*`, `Electric.cpp` |
| 1 Reed Piano | marteau feutre, anche d’acier plate lestée de soudure, capteur électrostatique, petit ampli et haut-parleurs | `TineVoice.*`, `Electric.cpp` |
| 2 Tonewheel Organ | 91 roues phoniques (rapports d’engrenages publiés), 9 tirettes, contacts qui claquent, fuite, percussion, vibrato à scanner, préampli à lampe | `Tonewheel.*` |
| 3 Ondes | oscillateur à battements, ruban, touche d’intensité, diffuseurs Principal, Palme (cordes sympathiques), Métallique (gong) | `OndesModel.*` |
| 4 Bell Tines | piano à lames « célesta » : lames nues frappées plus près du milieu, barre accordée deux octaves au-dessus, capteurs presque centrés | `TineVoice.*`, `Electric.cpp` |

La cabine rotative (orgue), le trémolo stéréo (piano à lames), le chorus et la réverbération sont les **effets de voix
communs** de la piste (`vfx.color` = Rotary / Tremolo, `vfx.chorus`, `vfx.reverb`) : le moteur ne les refait pas, les
presets les règlent. Aucun nom de marque dans l’interface.

## 1. Modèles physiques

### Piano à lames (Tine Piano) et Bell Tines

*Lame et barre.* La lame est une poutre encastrée-libre (Euler-Bernoulli) portant son ressort d’accord (masse ponctuelle
à 70–90 % de la longueur, μ = 0,06–0,40 de la masse de la lame). `tests/engines/electric/electric_modes.py` calcule par
éléments finis d’Hermite (160 éléments ; vérifié sur les racines exactes 1 : 6,2669 : 17,5475 : 34,386 et sur le cas
masse en bout de Laura et al. 1974, Ω₁ = 1,5573) les rapports de modes, les masses modales et les déformées, une entrée
tous les 3 demi-tons (`ElectricTables.cpp`, généré). Lame d’acier de 1,52 mm : longueurs obtenues 179 mm (La0) à
16 mm (Do8), soit les longueurs des harpes réelles ; rapports f₂/f₁ = 6,8–8,6 selon le ressort.
La barre est accordée sur la lame : deux oscillateurs couplés, écrits directement par leurs **modes normaux** — A (la
lame, exactement à la hauteur jouée) et B (la barre, de 0,2 à 0,8 % au-dessus ou au-dessous selon la touche), la lame
participant à B avec sin θ. D’où le battement lent et la longue tenue chantante ; l’étouffoir ne touche que la lame mais
vide la barre à travers la soudure. Un mode propre de la barre (≈ 5 × f₀ ; 4 × f₀ exactement pour Bell Tines) passe
dans la lame par la soudure : c’est la « cloche » de l’attaque, avec le 2ᵉ mode de la lame (7–8 × f₀), éteints en
quelques centaines de millisecondes. Une seconde polarisation (la lame balance aussi de côté : le marteau ne frappe
jamais parfaitement d’équerre) apporte une vie lente au 2ᵉ harmonique.
Pertes (T60 du fondamental, à Sustain 50 %) : 8 s à Do4, ∝ f^-0,65 (20 s au grave, 3 s à Do6) ; 2ᵉ mode 0,6 s ; 3ᵉ 0,2 s.

*Marteau.* Masse (11 g au médium, plus légère à l’aigu) à embout néoprène, contact en loi de puissance
F = K η^p (p = 2 : embout de caoutchouc dont la surface de contact croît) avec pertes de Hunt & Crossley, résolu par le
schéma linéairement implicite à quadratisation d’énergie de Ducceschi, Bilbao, Willemsen & Serafin (JASA 149, 2021) :
temps de contact et brillance suivent la vélocité comme sur la vraie mécanique (0,5 à 1,6 ms, mesures §3). Échappement :
un seul coup ; une lame encore en vibration est refrappée dans son mouvement.

*Capteur électromagnétique* (d’après Shear 2011, Falaize & Hélie JSV 2016, Pfeifle & Bader 2017). Le bout de la lame
passe devant la pièce polaire d’un aimant ; le flux dans la bobine dépend de la distance ρ du bout à l’axe du pôle :
Φ = 1 / (1 + ρ²/d²)² (pôle assimilé à une charge magnétique, champ en 1/r², perturbation du flux ∝ B²), et la tension
est dΦ/dt (calculée sur l’échantillon, en suréchantillonnage 2×). **Voicing** = décalage x₀ du pôle par rapport à la ligne
de repos de la lame (centré : octave et son de cloche ; x₀/d = 1/√5 ≈ 0,45 : fondamental pur ; par défaut 0,34 : le
fondamental avec une octave nette ; le grave est réglé un peu plus vers le fondamental), **Pickup** = distance d (proche :
le « bark », grognement quand on joue fort). Le technicien règle chaque capteur par rapport à l’excursion de la lame à
mezzo-forte ; la couche organique rend ce réglage inégal touche par touche. La bobine et l’entrée de l’ampli forment un
filtre résonant (SVF à topologie préservée, « Coil tone »).

*Ampli et haut-parleur* (commun aux modèles à marteau, voicings propres) : étage de lampe asymétrique (« Drive »,
marge de saturation propre au modèle), inclinaison de timbre à étagères du premier ordre (« Tone »), haut-parleur
(résonance de caisse, pic de membrane, coupure haute) dosé avec le direct (« Speaker »). Les gains glissent
échantillon par échantillon : tourner un bouton ne crépite pas.

### Piano à anches (Reed Piano)

Anche d’acier plate (4 mm × 0,9–0,6 mm) avec sa goutte de soudure au bout (μ = 2,2 au grave … 0,15 à l’aigu :
rapports f₂/f₁ = 14,5 … 7), son premier mode de torsion (excité par un coup décentré) ; marteau feutre (p = 2,3).
*Capteur électrostatique* (d’après Pfeifle, DAFx 2017 ; Pfeifle & Münster 2017) : l’anche passe dans une fente d’une
plaque chargée ; la capacité est un plateau adouci du recouvrement C(x) = ½[tanh((x−x₀+h)/s) − tanh((x−x₀−h)/s)], le
signal V·dC/dt : fondamental doux tant que l’anche reste sur le flanc, « morsure » (harmoniques pairs et impairs) quand
elle franchit les bords du plateau. Petit ampli à transistors (plus asymétrique, sature plus tôt) et petits
haut-parleurs (passe-haut 140 Hz, nasal vers 1,3 kHz). T60 : 4 s à Do4, ∝ f^-0,6.

### Orgue à roues phoniques (Tonewheel Organ)

*Générateur.* 91 roues entraînées par un moteur synchrone à 20 tr/s par 12 paires d’engrenages (dents menantes/menées
publiées : Do 85/104, Do♯ 71/82, Ré 67/73, Ré♯ 105/108, Mi 103/100, Fa 84/77, Fa♯ 74/64, Sol 98/80, Sol♯ 96/74,
La 88/64, La♯ 67/46, Si 108/70) ; roues 1–84 à 2, 4 … 128 dents, roues 85–91 (Do8–Fa♯8) à 192 dents sur les
engrenages Fa … Si. Écarts au tempérament égal **mesurés** (identiques aux valeurs publiées) : Do −0,58, Do♯ −0,68,
Ré +0,20, Ré♯ −0,09, Mi −0,14, Fa −0,68, Fa♯ +0,03, Sol +0,02, Sol♯ −0,71, La 0,00 (440 Hz exact), La♯ −0,29,
Si −0,59 cent ; roues à 192 dents +1,25 à +1,98 cent (quintes justes des roues à 128 dents). Toutes les roues tournent
en permanence : une roue partagée par deux touches (le 4' de Do4 et le 8' de Do5) est le même signal, en phase (la phase
est calculée en double précision à partir des tours du moteur). Chaque roue a son niveau et un peu de 2ᵉ et 3ᵉ
harmonique de son profil de dents (davantage au grave), fixés pour une instance.
*Tirettes* 16', 5⅓', 8', 4', 2⅔', 2', 1⅗', 1⅓', 1' (0–8, 3 dB par cran), repli aux deux bouts du générateur ; les
harmoniques sont tempérés (la tierce 1⅗' est la roue tempérée, 14 cents sous la 5ᵉ harmonique pure).
*Contacts.* Neuf contacts par touche, un par barre omnibus, qui se ferment chacun à son instant pendant la course de la
touche (1,2–3,7 ms) et peuvent rebondir : la roue est branchée à la phase où elle se trouve — c’est le **clic de
touche**, réglable (« Key click » 0 : rampe de 4 ms, aucun clic ; 100 : commutation franche et rebonds). Ils
s’ouvrent au relâchement (clic de relâche). Leur résistance varie un peu d’une note à l’autre (contacts oxydés).
*Fuite* : chaque barre reçoit un peu de la roue du même arbre (4 octaves plus haut) et du filtre voisin ; une tirette à
0 laisse passer une trace.
*Percussion* à déclenchement unique (seulement quand toutes les touches étaient relevées), sur le 2ᵉ (roue 4') ou le
3ᵉ (roue 2⅔') harmonique de toutes les touches tenues, par une enveloppe commune (T60 1 s rapide, 4 s lente) ; elle
prend la barre 1' (la tirette 1' se tait) et, en volume Normal, les tirettes perdent 3 dB, comme sur la console.
*Vibrato / chorus à scanner* : ligne à retard LC à 9 prises (pas de 0,125 ms, filtrage passe-bas) lue par un scanner
capacitif tournant à 6,86 Hz qui monte et redescend la ligne (V1/V2/V3 : un tiers, deux tiers, toute la ligne, soit
environ ±8, ±14, ±24 cents ; estimation) ; la plaque du rotor passe d’une plaque du stator à l’autre (mélange lissé de
deux prises : le léger escalier caractéristique). C1–C3 mélangent à parts égales le signal balayé et le direct.
*Préampli à lampe* (« Drive », marge de saturation : un accord de 4 notes toutes tirettes sorties sature doucement
sans écrêter), filtre de timbre, haut-parleur de console dosable (« Speaker » ; 0 quand la cabine rotative de la piste
fait le haut-parleur).
*Accordages microtonaux.* « Tuning » = Gears (rapports d’engrenages) ou Exact (générateur réaccordé au tempérament
égal). Une note fractionnaire décale les roues de cette touche de la fraction (l’orgue suit tout accordage, à 0,02 cent) ;
les notes du tempérament égal gardent les roues partagées.
*Dérive* : la vitesse du moteur (±0,025 % à Life 100 %).

### Ondes

*Source* : oscillateur à battements presque pur, suivi des filtres de timbre — Sine, Peak (impulsions arrondies :
harmoniques en phase cosinus), Square, Creux (harmoniques impairs, chalumeau de clarinette), Nasal (impulsion à travers
deux formants nasaux). Synthèse additive (40 harmoniques, récurrence de phaseurs complexes, harmoniques effacés avant
Nyquist : aucun repliement), changement de timbre fondu sur 16 échantillons. « Breath » : bande de bruit (deux
passe-bandes en série) qui suit la hauteur, le « souffle ». L’oscillateur tourne librement (chaque note commence à une
autre phase) et dérive lentement de hauteur (±0,4 à ±2,9 cents selon Wear, à Life 100 %).
*Ruban* (« Play » = Ribbon) : la bague glisse le long du fil ; glissando entre notes liées (système masse-ressort du
doigt légèrement sous-amorti : courbe en S, léger dépassement, plus long pour un grand intervalle), le doigt se pose à
quelques cents et corrige (∝ Life), vibrato du doigt (vitesse et profondeur irrégulières, légèrement asymétrique,
retardé et fondu, réduit pendant les glissés), tremblement de la main. « Keyboard » : notes nettes.
*Touche d’intensité* : la pression de la main gauche fait baisser une résistance : l’attaque est un geste (rapide pour
une touche dure, lente pour une touche douce, deux pôles en cascade), volume ∝ pression^1,6. MPE : la pression conduit
la touche, le timbre (CC74) la brillance, le bend le ruban.
*Diffuseurs* (dosables, comme sur l’instrument) :
- **Principal** : haut-parleur à membrane en caisse (résonance de caisse 70 Hz, pic de membrane, coupure 7,5 kHz,
  limite d’excursion douce).
- **Palme** : haut-parleur qui fait vibrer une table portant 24 cordes métalliques ; elles résonnent par sympathie
  (boucles de Karplus-Strong accordées par passe-tout de Thiran, gain de résonance égal pour toutes), accordées
  chromatiquement ou **sur l’harmonie courante** (`setHarmonyPitches`, tout accordage, accord en trois octaves puis
  gamme) ; une corde réaccordée est d’abord étouffée (12 ms) : un halo de cordes autour de chaque note.
- **Métallique** : gong (plaque) mû par un transducteur à bobine : rayonnement large bande de la plaque sous le
  transducteur, 48 modes inharmoniques (24 en qualité Éco, 110 Hz – 8 kHz, longs au médium) nourris sous 2,5 kHz ;
  non-linéarité d’étirement de la plaque (type von Kármán, quadratique et saturante) en cascade : modes graves →
  médiums et aigus, médiums → aigus ; raidissement (les modes montent quand la plaque est poussée fort). « Gong » règle
  cette non-linéarité : le scintillement fleurit sur les notes longues et fortes.
Jeu « Solo » (monophonique, notes liées glissées, retour à la note tenue) ou « Duo » (deux voix, chacune son ruban).

## 2. Couche organique (`organic/Organic.h`)

| Écart | Piano à lames / anches / Bell Tines | Orgue | Ondes |
|---|---|---|---|
| vélocité (par note) | vitesse du marteau | course de la touche (étalement des contacts) | pression de la touche |
| dureté, brillance | raideur du contact ; obliquité du coup (2ᵉ polarisation / torsion) | — | vitesse du geste, brillance |
| position | point de frappe sur la lame | — | — |
| hauteur | ±0,4 × écart de note (la lame est fixe) | aucune (les roues sont fixes) | le doigt se pose à côté puis corrige |
| déclin, micro-retard, panoramique, bruit | T60, arrivée du marteau, place dans l’image, bruit mécanique | instant des contacts, résistance des contacts | vitesse et profondeur du vibrato, départ du geste |
| par touche (Wear) | justesse, distance et décalage du capteur, accord et sens du battement de la barre, déclin, écart des polarisations | niveaux, harmoniques et fuites de chaque roue | — |
| dérive lente | chaleur de la lampe (polarisation de l’étage) | vitesse du moteur, lampe | justesse de l’oscillateur |
| mémoire | une lame qui vibre encore est refrappée dans son mouvement (état physique conservé) | — | — |

« Life » 0 % : notes identiques à l’échantillon près (mesuré) ; Life 50 % : un musicien attentif.

## 3. Mesures (`build/tools/penombre_test_electric`, tables `docs/electric/*.csv`)

**Hauteur** (Life 0, Wear 0 ; fondamental mesuré moins hauteur demandée moins l’erreur d’accord propre à la touche,
`Organic::keyCents`, ±1,5 cent ici) : lames −0,57…+0,28 ct, anches −0,03…+0,04, Bell Tines −0,95…+0,47 (le mode B de la
barre, non résolu, tire un peu la hauteur perçue), Ondes −0,00…+0,07 ; notes fractionnaires (60,37 ; 84,5) exactes.
Orgue : le moteur joue les valeurs d’engrenages à 0,015 ct ; « Exact » : 0,015 ct du tempérament égal.

**Harmoniques du capteur selon la vélocité** (dB par rapport au fondamental, son tenu 0,25–0,6 s ; `harmonics.csv`) :

| | v 0,3 | v 0,6 | v 0,8 | v 1,0 |
|---|---|---|---|---|
| lames Do3 H2 / H3 | −17 / −20 | −9 / −10 | −5 / −4 | 0 / 0 |
| lames Do4 H2 / H3 | −19 / −25 | −13 / −15 | −9 / −10 | −5 / −6 |
| lames Do5 H2 / H3 | −22 / −27 | −15 / −17 | −11 / −12 | −7 / −7 |
| anches Do4 H2 / H3 | −19 / −38 | −16 / −30 | −14 / −26 | −13 / −23 |
| anches Do5 H2 / H3 | −28 / −54 | −23 / −43 | −20 / −38 | −18 / −34 |

Le centroïde spectral de Do4 (lames) double de pp à ff (566 → 1087 Hz) : le « bark » vient de la montée des harmoniques
(pairs et impairs) quand l’excursion de la lame approche puis dépasse l’axe du pôle. Attaque (lames, Mi4, vélocité 0,5,
0–60 ms) : 2ᵉ mode de la lame −22 dB, partiel de la barre −27 dB sous le fondamental, −32 dB à 60–200 ms.
**Temps de contact du marteau** : lames 1,6 → 1,3 ms (Do3), 1,0 → 0,8 ms (Do4), 0,7 → 0,5 ms (Do5) de pp à ff ;
anches (feutre) 3,0 → 1,8 ms (Do3), 3,9 → 3,3 ms (Do4).
**Déclin du fondamental** (T60 mesuré / visé, s) : lames 20,7/19,7 (Do2), 12,8/12,6, 8,0/8,0 (Do4), 5,1/5,1, 3,2/3,3 (Do6) ;
anches 9,3/9,2, 6,1/6,1, 4,0/4,0, 2,5/2,6, 1,7/1,7 ; Bell Tines 19,5/18, 13,5/13, 9,3/9,2, 6,5/6,5, 4,5/4,6.
Les valeurs visées sont des estimations (pas de mesures publiées à disposition) : longue tenue des lames, plus courte
pour les anches.
**Niveau** (vélocité 0,8, réglages par défaut, crête) : −15 dBFS à ±1,9 dB (lames), ±2,2 (anches), ±2,6 (Bell Tines),
±2,6 (Ondes) de Do2 à Do7, irrégularités de l’instrument comprises ; orgue : une note 888000000 −14,2 dBFS, accord de
4 notes toutes tirettes sorties −1,9 dBFS (pas d’écrêtage).
**Organique** (8 Do4 identiques, vélocité 0,7, Life 50 %) : écart-type du centroïde 1,5 % (lames), 1,8 % (anches),
2,2 % (Bell Tines), 1,0 % (orgue : contacts), 2,8 % (Ondes, timbre Creux) ; écart-type de hauteur 0,15 ct (0,02 orgue,
0,39 Ondes). Life 0 : lames, anches, Bell Tines identiques à l’échantillon près ; orgue et Ondes : spectres identiques
(centroïde ±0,5 % et ±0,1 %), formes d’onde différentes par nature (roues et oscillateur tournent librement).
**Clics** (bouffée au-dessus de 8 kHz aux événements, dB au-dessus du niveau stable avant/après, masquée sous −70 dB) :
relâchement 0,0–0,1 dB, vol de voix 0,0–0,2 dB, sauts de paramètres 0,1–1,7 dB, orgue Key click 0 : 3,4 dB (contre 51,7 dB
voulus à Key click 100), tirettes et réglages de l’orgue 2,0 dB, Ondes (glissés, relâchements, changements de timbre et
de diffuseurs) 2,1 dB, changement de modèle en jouant 5,7 dB (la chaîne de sortie passe d’un voicing à l’autre en
fondu de 20 ms).
**Fuzz** : paramètres, notes, expressions et modèles aléatoires, 320 segments à 44,1 / 48 / 96 / 192 kHz, Éco et Haute :
sortie toujours finie, crête du moteur ≤ 1 (limiteur doux). **Aucune allocation** dans setParams / noteOn / noteOff /
noteExpression / setHarmonyPitches / process (opérateur new compté).
**CPU** (un cœur, hôte 48 kHz, % du temps réel) :

| | Haute (2×) | Éco |
|---|---|---|
| lames, 8 notes tenues | 1,05 % | 0,55 % |
| anches, 8 notes tenues | 1,26 % | 0,64 % |
| Bell Tines, 8 notes tenues | 1,07 % | 0,57 % |
| orgue, accord de 4 notes, toutes tirettes, percussion, C3 | 2,26 % | 1,12 % |
| orgue, accord de 8 notes, 888000000, C3 | 3,35 % | 1,91 % |
| Ondes, Principal + Palme + Métallique | 2,46 % | 1,12 % |

WebAssembly : non mesuré (pas d’Emscripten dans l’environnement de développement) ; on peut attendre environ deux
fois le coût natif. L’instrument complet (`penombre_render`, piste 6 sur Electric) tourne à 4,7–5 % d’un cœur.

## 4. Paramètres

Première couche (huit commandes, `addLayer`) : **Model**, puis les macros **Tone** (voicing, bobine, timbre ; brillance
des Ondes), **Bark** (capteur plus proche, drive, dureté ; gong des Ondes), **Decay** (tenue, étouffoir ; relâchement
et cordes de la Palme), **Bell** (cloche de la barre, dureté ; clic et fuite de l’orgue ; souffle), **Drawbars**
(registration de l’orgue : monte 4', 2⅔', 2', 1⅗', 1'), **Speakers** (Palme et Métallique contre Principal ;
haut-parleur des pianos et de l’orgue), **Motion** (vibrato du ruban, Life, glissé).
Sections : Hammer, Tine / Reed, Pickup, Amp (Drive, Tone, Speaker, Level), Drawbars, Organ (Key click, Leakage,
Tuning), Percussion, Vibrato (Scanner), Ondes (Wave, Brightness, Breath, Touch, Release, Players), Ribbon (Play, Glide,
Vibrato, Vibrato rate, Vibrato delay), Speakers (Principal, Palme, Métallique, Palme tuning, Palme ring, Gong), Voices
(Polyphony 1–16), Organic (Life, Wear).
Qualité : Éco = taux de l’hôte ; Haute et Ultra = 2× (capteurs et lampes non linéaires, clics de touches larges bande).

## 5. Presets

| Nom | Catégorie | Idée | Effets de voix |
|---|---|---|---|
| Lullaby Tines | Keys | lames douces et chaudes, capteurs éloignés | Tremolo lent, Plate 18 % |
| Velvet Stage | Keys | le piano de scène : doux, grogne quand on appuie | Chamber 14 % |
| Dream Tines | Pads | longue tenue, chorus lent | Chorus I, Hall 24 % |
| Suitcase Tremolo | Keys | dans sa propre caisse, trémolo stéréo | Tremolo, Chamber 12 % |
| Night Bark | Keys | capteurs proches, ampli chaud | Plate 12 % |
| Glass Bells | Bells | Bell Tines : octave scintillante, barre de verre | Chorus I léger, Plate 25 % |
| Music Box Tines | Bells | petites lames dures qui sonnent après la touche | Halo 20 %, Hall 28 % |
| Gritty Reeds | Keys | anches poussées, petit ampli qui mord | Chamber 12 % |
| Classroom Reeds | Keys | anches douces avec leur trémolo | Tremolo, Wood Room 16 % |
| Gospel Slow Rotary | Organ | tirettes graves, percussion 3ᵉ, C3 | Rotary lent, Chamber 12 % |
| Soft Chapel | Organ | flûtes 8' 4' 2', C1, son sombre | Hall 30 % |
| Dark Drone Organ | Drones | 16' + quinte, ton sombre | Rotary très lent, Hall 35 % |
| Jazz Percussion | Organ | 888000000, percussion 3ᵉ rapide, clic net | Rotary, Plate 10 % |
| Ondes Palme Halo | Soloist | sinus du ruban dans la Palme accordée sur l’harmonie | Hall 30 % |
| Ondes Métallique | Soloist | impulsions dans le gong | Hall 24 % |
| Ondes Creux Voice | Soloist | timbre creux, vibrato du doigt | Chamber 20 % |

Chaque preset règle « Level » pour que les presets aient un niveau voisin (−21 à −26 dBFS RMS sur leur phrase).

## 6. Rendus (`renders/electric_mp3/`)

- `preset_NN_*.mp3` : chaque preset sur une courte phrase (≈ 22 s ; La m – Fa – Do/Mi – Sol ; claviers : basse, main
  gauche tenue, arpège, mélodie ; orgue : accords tenus, ou rejoués détachés quand la percussion est active ; Ondes :
  une ligne chantée liée). **Les effets de voix (chorus, couleur, réverbération des presets) n’existent pas encore dans
  cette branche** : ces rendus passent par la réverbération d’envoi existante du projet (Clouds, `fx/CloudsReverb`), à
  un niveau dérivé de `vfx.rvmix`, en remplacement ; l’orgue y est entendu sans cabine rotative, les lames sans trémolo.
- démonstrations (moteur seul, sec sauf mention) : `demo_tine_bark_ladder_e4/c3` (échelle de vélocités : le bark),
  `demo_reed_bite_ladder_c4`, `demo_bell_tines_ladder_c5`, `demo_tine_tonebar_beat` (battement lent de la barre),
  `demo_organ_registrations` (888000000, 008000000, 008800000, 006802000, 838000003, 888888888, 008080600),
  `demo_organ_key_click_0_50_100`, `demo_organ_percussion` (2ᵉ rapide, 3ᵉ rapide, 3ᵉ lente, 3ᵉ douce, puis legato :
  un seul déclenchement), `demo_organ_scanner_off_v1_v2_v3_c1_c2_c3`, `demo_ondes_ribbon_glissandi_palme` (glissandi,
  cordes de la Palme sur l’harmonie qui change ; réverbe d’envoi), `demo_ondes_principal_palme_metallique` (la même
  ligne dans chaque diffuseur), `demo_ondes_metallique_gong_drive` (gong de plus en plus poussé),
  `demo_organic_8_notes_life50_then_life0`.

Regénérer : `ninja -C build penombre_test_electric && build/tools/penombre_test_electric presets demos mp3` (WAV dans
`build/electric_wav/`, MP3 192 kb/s par ffmpeg). Tests seuls : `build/tools/penombre_test_electric` (ou
`… only pitch organic clicks fuzz alloc cpu`). Tables modales : `python3 tests/engines/electric/electric_modes.py`.

## 7. Limites (honnêtes)

- **Rien n’a été écouté** : tout a été réglé par mesures (spectres, spectrogrammes, formes d’onde, niveaux) et par la
  physique. Les réglages par défaut et les presets doivent être jugés à l’oreille et retouchés.
- Plusieurs grandeurs sont des **estimations raisonnées**, pas des mesures publiées : masses et positions des ressorts
  d’accord, dimensions des anches et masses de soudure, T60 visés, rapport du partiel de la barre (≈ 5 f₀), raideurs
  des embouts, profondeurs V1–V3 du scanner, T60 de la percussion (1 s / 4 s, valeurs usuelles des clones), niveaux de
  fuite. Les articles cités (Shear 2011 ; Gabrielli, Cantarini, Castellini & Squartini, JASA 148, 2020 ; Pfeifle 2017 ;
  Falaize & Hélie 2016) n’ont pu être consultés qu’à travers leurs résumés.
- La loi de flux du capteur magnétique est une forme analytique simple (pôle = charge magnétique), pas un calcul de
  champ ; celle du capteur électrostatique est un plateau adouci.
- La barre est réduite à deux modes normaux et un partiel propre ; la seconde polarisation à deux modes.
- Le Métallique est un gong stylisé (48 modes, étirement quadratique saturant) : il colore et scintille, ce n’est pas une
  simulation de plaque de von Kármán complète. La Palme a 24 cordes (deux octaves chromatiques, ou l’accord et la gamme
  courants), modélisées par des boucles à retard sans couplage entre elles.
- L’orgue : 16 notes simultanées ; la fuite ne reprend que deux roues par touche (pas tout le générateur) ; pas de
  pédalier ni de second clavier ; sa variation d’une note à l’autre reste petite (1 %), comme sur l’instrument.
- Pas de pédale de sustain (l’interface n’en a pas) ; Ondes : deux voix au plus (Duo).
- Les effets de voix n’ont pas pu être entendus avec le moteur (construits en parallèle) : leurs réglages dans les
  presets sont prudents.
- WebAssembly non mesuré.
