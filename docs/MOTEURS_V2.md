# Moteurs de nouvelle génération — cahier des charges

Demande (17 décembre 2026) : revoir **toutes** les machines sonores pour des modèles physiques **ultra
réalistes**, qui restent **musicaux** et **organiques** — chaque note jouée très légèrement différente —, avec
des **presets beaux**, une **réverbération algorithmique de haute qualité intégrée aux sons**, du **chorus** et
des effets **originaux**. Ne pas chercher à retrouver le son des anciens moteurs.

## Les huit emplacements

L’ordre est celui du choix « Engine » de chaque piste (`EngineType`, `engines/EngineRegistry.cpp`). Chaque
emplacement a son dossier `core/src/engines/<dossier>/` et un en-tête `<Nom>.h` qui définit `pnb::<Nom>`
(`kId`, `kName`, `addParams`, `presets`). Tant qu’un moteur n’est pas livré, son en-tête contient un
remplaçant (`Placeholder.h`).

| # | Dossier / kId | Nom (UI) | Contenu |
|---|---|---|---|
| 0 | `piano` | Piano | Pianos à cordes frappées : grand de concert, demi-queue, droit, droit à feutre (modérateur), vieux droit, piano préparé |
| 1 | `strings` | Strings | Cordes frottées (violon, alto, violoncelle, contrebasse, viole), pincées (harpe, guitares, pizzicato), pupitres de N musiciens |
| 2 | `winds` | Winds | Vents : flûtes, clarinette, hautbois / anches, flûte de Pan, shakuhachi, ocarina, harmonium et accordéon (anches libres), orgue à tuyaux |
| 3 | `voices` | Voices | Voix : conduit vocal physique et source glottique, chœurs de N chanteurs tous différents, voyelles, bouche fermée, chant diphonique |
| 4 | `lames` | Lames (Mallets) | Percussions accordées (déjà livré) : à rafraîchir avec la couche organique et des presets ; marimba et vibraphone |
| 5 | `resonators` | Resonators | Cloches, bols chantants (frappés et frottés), gongs et tam-tam non linéaires, plaques, membranes, bois et pierres, harmonica de verre |
| 6 | `electric` | Electric | Piano à lames métalliques (tine), piano à anches électrostatique, orgue à roues phoniques, Ondes (ruban, diffuseurs) |
| 7 | `analog` | Analog | Synthèse analogique modélisée au niveau des composants : poly, basse, machine à cordes ; chaque voix est une carte différente |

Pas de noms de marques dans l’interface (pas de « Rhodes », « Wurlitzer », « Hammond », « Leslie », « Juno »…).
Les anciens moteurs (`FeltPiano`, `BowedString`, `ModalObject`, `Poly60`, `Minotaure`, `Ondes`, `Choir`,
`Friction`) restent compilés mais ne sont plus enregistrés ; leur code peut être réutilisé, puis ils seront retirés.

## Couche organique commune (`core/src/organic/Organic.h`)

Chaque moteur possède un `Organic` par instance et enregistre `Organic::addParams(b)` (paramètres « Life » et
« Wear », section *Organic*) :

- **Variation par note** (`note()` → `NoteVariation`) : vélocité, point d’excitation, dureté du contact,
  brillance, déclin, micro-retard, position stéréo, écart des cordes à l’unisson, bruit d’excitation, et une
  graine différente à chaque note. Tirage gaussien corrélé comme la physique (un coup plus fort que voulu est
  aussi plus dur et plus brillant). « Life » 0 % = machine, 50 % = musicien attentif, 100 % = jeu lâche.
- **Individualité de l’instrument** (`keyCents`, `keyBrightness`, `keyDecay`, `keySpread`, `keyGauss`) :
  erreurs fixes, touche par touche, pour une instance donnée (graine = piste). « Wear » 0 % = instrument neuf
  juste accordé, 100 % = vieil instrument.
- **Dérive lente** (`Drift`) : marche aléatoire douce proche de 1/f (température, main du musicien).
- **Mémoire** (`memory()`) : intensité et fraîcheur du jeu de chaque touche (feutre tassé, corde qui vibre encore).

Chaque moteur décide de ce que veut dire chaque écart pour son modèle. La variation doit s’entendre comme de la
vie, jamais comme du désaccord ou de l’instabilité.

## Effets de voix par piste (`tN.vfx.*`)

Après le moteur (et le *Corps*), avant le niveau et les départs : **couleur → chorus → réverbération**, au taux
de l’hôte. Font partie du son et des presets.

| id | Nom | Plage | Défaut |
|---|---|---|---|
| `chorus` | Chorus | Off, Chorus I, Chorus II, Ensemble, Dimension, Vibrato | Off |
| `chrate` | Chorus rate | 0,05–8 Hz | 0,6 |
| `chdepth` | Chorus depth | 0–100 % | 50 |
| `chmix` | Chorus mix | 0–100 % | 50 |
| `color` | Colour | Off, Tape, Dust, Rotary, Tremolo, Halo, Swell | Off |
| `coloramt` | Colour amount | 0–100 % | 50 |
| `colorrate` | Colour rate | 0–100 % | 50 |
| `reverb` | Reverb | Off, Plate, Hall, Chamber, Wood Room, Cloud, Shimmer, Spring | Off |
| `rvsize` | Size | 0–100 % | 50 |
| `rvdecay` | Decay | 0,2–30 s | 2,5 |
| `rvpredelay` | Pre-delay | 0–250 ms | 12 |
| `rvdamp` | Damping | 0–100 % | 40 |
| `rvlow` | Low decay | 0–100 % | 50 |
| `rvmod` | Modulation | 0–100 % | 30 |
| `rvwidth` | Width | 0–100 % | 100 |
| `rvmix` | Reverb mix | 0–100 % | 25 |

Couleurs : *Tape* (saturation, pleurage, souffle), *Dust* (poussière, craquements, bande étroite), *Rotary*
(cabine rotative physique : pavillon et tambour, Doppler, modulation d’amplitude, caisse), *Tremolo* (amplitude
ou harmonique), *Halo* (résonateurs sympathiques accordés sur l’accord en cours), *Swell* (la réverbération
s’épanouit après la note). Réverbérations : réseaux de retards à rétroaction de haute qualité (densité modale,
pas de résonance métallique ni d’écho flottant, stéréo décorrélée, modulation sans effet de chorus), *Plate*
(type Dattorro), *Spring* (modèle physique de ressort dispersif), *Shimmer* (transposition dans la boucle).

## Presets (`core/src/presets/Preset.h`)

Chaque moteur fournit `static const std::vector<Preset>& presets()` : **12 à 16 presets** nommés (anglais),
classés par catégorie, avec une phrase de description. Un preset fixe les paramètres du moteur, les effets de
voix (`vfx.*`) et éventuellement le corps (`mix.body`, `mix.bodymix`, `mix.bodysize`). Appliquer un preset
remet d’abord le moteur et les effets de voix aux valeurs par défaut. Chaque preset doit être **beau seul**,
prêt pour la musique de Pénombre (Glass, Pärt, Frahm, Reznor/Ross) : intime, chaleureux, vivant.

## Exigences de chaque moteur

- **Physique** : modèles issus de la littérature (citer les articles), validés par des mesures publiées
  (partiels, inharmonicité, déclin par partiel, temps de contact, centroïde spectral selon la vélocité…).
  Code MIT/BSD/0BSD/zlib/Apache réutilisable avec sa notice ; GPL ou sans licence : seulement d’après les articles.
- **Musicalité** : une note à vélocité 0,8 autour de −15 dBFS crête, réponse en vélocité naturelle, attaques
  propres, relâchements naturels, aucun clic (vol de voix, arrêt, changement de paramètre), polyphonie,
  hauteur exacte (notes fractionnaires : accordages microtonaux), `setHarmonyPitches` pour les résonances.
- **Organique** : `Organic` branché sur la physique ; montrer que 8 frappes identiques donnent 8 notes
  différentes mais du même instrument (écart-type du centroïde 1–3 %, hauteur < 2 cents à Life 50 %).
- **Temps réel** : aucune allocation ni verrou dans `setParams`, `noteOn`, `noteOff`, `process` ; 8 notes
  tenues ≤ 5 % d’un cœur en natif à 48 kHz en qualité Haute (mesurer aussi en WebAssembly) ; qualité Éco moins
  chère. Pas de dénormaux, sortie finie quels que soient les paramètres (test de fuzz).
- **Interface** : huit commandes principales (`addLayer`, `engines/Macros.h`), le modèle en premier ; noms en
  anglais ; détail rangé en sections claires.
- **Livrables** : `tests/engines/<dossier>/` (tests + rendus), `docs/<dossier>/README.md` (modèle, sources,
  mesures, limites), `renders/<dossier>_mp3/` (chaque preset seul sur une courte phrase, plus des démonstrations).
