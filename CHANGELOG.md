# Notes de version

Chaque section `## X.Y.Z` devient la note de la version publiée sur GitHub (workflow macOS) ; l’instrument
en affiche les premières lignes dans son menu de mise à jour.

## 0.4.0 — 23 décembre 2026

**Une façade plus lisible : le séquenceur et le son sont séparés.**

- **Deux familles, deux couleurs** : orange pour le séquenceur (*Harmony*, *Pattern*, *MIDI out* : quelles notes),
  bleu pour le son (*Voice*, *Mix*, *FX* : comment elles sonnent). Les LFO gardent chacun leur couleur.
- **Trois commandes différentes** : un potard pour une quantité, une fenêtre de sélection pour un choix, un
  interrupteur pour marche / arrêt.
- **Un schéma sous chaque commande** : il montre le réglage et s’anime quand on le tourne.
- **L’écran montre l’effet du geste** : les notes que la piste va jouer glissent vers leur nouvelle place, avec le
  contour de ce qu’elles étaient. Une phrase explique chaque réglage.
- **La page *Pattern*** réunit l’essentiel de chaque algorithme en huit commandes ; les autres banques vont plus loin.
- **La page *Harmony*** montre la gamme en cercle et les accords de la progression.
- **Téléphone** : les pages sont en haut de l’écran.
- **Application et plugins** : la fenêtre pouvait rester vide très longtemps à l’ouverture ; corrigé.

## 0.3.0 — 22 décembre 2026

**Toutes les machines sonores sont nouvelles.** Les huit anciens moteurs sont remplacés ; les réglages
de voix enregistrés avec la 0.2.0 ne sont pas repris.

- **Huit moteurs en modélisation physique** : Piano, Strings, Winds, Voices, Mallets, Resonators, Electric, Analog.
- **Chaque note est légèrement différente** : *Life* règle la part de vie du jeu, *Wear* l’âge de l’instrument.
- **128 presets**, seize par moteur, avec leur chorus, leur couleur et leur réverbération.
- **Réverbération algorithmique intégrée à chaque piste**, cinq chorus, et des couleurs : bande, poussière, cabine
  tournante, trémolo, halo, montée.
- **Treize scènes** refaites avec les nouveaux instruments.
- **Navigateur** : voix et réverbération demandent moins de calcul ; sur téléphone, la page ne s’ouvre plus par
  erreur en format tablette et affiche le nom du preset.
- L’application ne demande plus l’accès au micro : l’entrée audio est retirée.

## 0.2.0 — 7 décembre 2026

Première version téléchargeable pour macOS (application, Audio Unit, VST3 ; Apple Silicon et Intel).

- **Voix en deux couches** : huit commandes principales par moteur, dont des macros qui en bougent plusieurs,
  puis tous les réglages de détail.
- **Lames** : nouveau moteur physique pour les percussions accordées rares et les jouets : piano jouet,
  glockenspiel, célesta, boîte à musique, kalimba, handpan, tambour à langues, gendèr, crotales, verres,
  et mélanges de deux modèles.
- **Friction** : corde physique frottée, pincée, frappée ou soufflée, avec cordes sympathiques ; on la frotte
  du doigt sur l’écran.
- **34 accordages microtonaux** (tempéraments anciens, intonation juste, maqamat, ragas, gamelan, EDO,
  Bohlen–Pierce) et import de gammes Scala.
- **Séquenceur MIDI six pistes** : page MIDI, canal par piste, MPE, MIDI Tuning Standard, horloge.
- **Espace** : réverbération à convolution sur douze lieux réels ; **Corps** : caisses d’instruments mesurées.
- **Clear track / Clear all** avec annulation, affichage stabilisé.
- **Mises à jour intégrées** : le menu PÉNOMBRE (en haut à gauche) propose la nouvelle version et l’installe.

## 0.1.0

Première version de travail : six pistes génératives, sept moteurs, écho à bande, réverbération Clouds,
quatre LFO.
