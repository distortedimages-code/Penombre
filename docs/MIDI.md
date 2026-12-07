# Pénombre comme séquenceur MIDI

Chacune des six pistes peut jouer sa voix interne, piloter un instrument externe en MIDI, ou les deux. Le même
moteur fabrique les messages pour le plugin (bus de sortie MIDI de l'hôte, sortie MIDI de l'application autonome) et
pour le navigateur (Web MIDI). Code : `core/src/midi/MidiOut.*`, `Engine::midiTracks` ; tests :
`tests/test_tuning.cpp` (`testMidiHelpers`, `testMidiEngine`).

---

## 1. Paramètres

Par piste (page MIDI, banques *TRACK n*, *DESTINATIONS*, *CHANNELS* ; les pads 1 à 6 font passer chaque piste de *INT* à *MIDI* puis *BOTH*) :

| id | nom | valeurs |
|---|---|---|
| `tN.mix.dest` | Destination | **Interne** (la voix), **MIDI** (seulement la sortie MIDI : la voix n'est plus calculée, économie de CPU), **Les deux** |
| `tN.mix.chan` | Canal MIDI | 1..16 (par défaut le numéro de la piste) |
| `tN.mix.transp` | Transpo MIDI | −48..+48 demi-tons (touches en mode *Touches*), sur la sortie MIDI seulement |
| `tN.mix.lo`, `tN.mix.hi` | Note min, Note max | les notes sont repliées par octaves (par périodes en mode *Touches*) dans cette tessiture |

Globaux (page MIDI, banque *PITCH · CLOCK* ; le chemin *MIDI OUT ▸ … ▾* ou le pad *OUTPUT* choisit la sortie Web MIDI) :

| id | nom | valeurs |
|---|---|---|
| `g.midipitch` | Hauteurs MIDI | **12-TET (arrondi)**, **Touches**, **MPE**, **MTS SysEx** (§ 2) |
| `g.bendrange` | Plage bend | 1..96 demi-tons (48 par défaut, valeur MPE) |
| `g.midiclock` | Horloge MIDI | émet l'horloge (24 impulsions par noire) et le transport |

Les notes jouées au clavier, au MIDI entrant, sur les pads de la page BOW et le bourdon passent par la même
sortie : une piste « MIDI » se joue aussi à la main.

---

## 2. Hauteurs microtonales sur MIDI

| Mode | Note envoyée | Justesse |
|---|---|---|
| 12-TET (arrondi) | demi-tempéré le plus proche de la hauteur (sans le diapason) | celle du synthé |
| Touches | la touche elle-même (= note MIDI en 12 cases ; un pas par touche en accordage à degrés) | celle d'un synthé accordé sur la même gamme Scala (correspondance linéaire) ou client MTS-ESP de Pénombre maître |
| MPE | demi-ton le plus proche + **pitch bend** sur un canal membre propre à la note | exacte (bend 14 bits : 48/8192 ≈ 0,6 c avec ±48) |
| MTS SysEx | demi-ton le plus proche, touche réaccordée juste avant la note | exacte (1/16384 de demi-ton) |

**MPE** : zone basse, canal 1 gestionnaire, canaux 2–16 membres partagés par toutes les pistes en MIDI (le canal
de piste est ignoré). À l'entrée dans ce mode (et à chaque changement de sortie), Pénombre envoie le message de
configuration MPE (RPN 6 = 15 sur le canal 1), la plage de bend (RPN 0) : ±2 sur le canal 1, ±`g.bendrange` sur
les membres, et recentre les bends. Chaque note prend le canal libre relâché depuis le plus longtemps (les queues de
relâchement finissent en paix) ; s'il n'y en a pas, le plus ancien est volé (note-off d'abord). Le bend part juste
avant la note : `valeur = 8192 + (hauteur − note) / plage × 8192`. En quittant le mode, la zone est désactivée
(RPN 6 = 0).

**MTS SysEx** : *MIDI Tuning Standard*, changement d'accord **temps réel d'une note** :

```
F0 7F 7F 08 02 00 01 kk xx yy zz F7
            │  │  │  │  └─────── fréquence : demi-ton xx + fraction (yy·128 + zz) / 16384
            │  │  │  └── touche
            │  │  └── 1 changement
            │  └── programme d'accord 0
            └── 08 02 : MTS, single note tuning change (temps réel, tous appareils 7F)
```

La note part sur le canal de sa piste avec le numéro du demi-ton le plus proche ; la touche n'est réaccordée que si
le synthé ne l'a pas déjà à cette hauteur (Pénombre garde la table de ce qu'il a envoyé). Si une autre note tient
déjà cette touche à une autre hauteur, la touche voisine libre est prise : tout accordage, même 53-EDO, passe sans
limite de 128 touches. En quittant le mode, les touches réaccordées sont rendues au 12-TET (messages groupés).
Dans le navigateur, le SysEx exige la permission `sysex` : `PNB_MIDI.enableSysex()`.

**MTS-ESP** (plugin) : voir `docs/TUNING.md` § 6 — en maître, avec le mode *Touches*.

---

## 3. Horloge et transport

- `F8` 24 fois par noire, chacune sur **l'échantillon** où tombe son temps (`(n / 24 − début du bloc) × échantillons
  par temps`, arrondi vers le bas) ; un tick qui tombe sur le premier échantillon du bloc suivant attend ce bloc. Pas
  d'accumulation d'erreur : le test joue une heure à 120 BPM (172 800 ticks, aucun manquant, aucun en trop, au plus 1
  échantillon d'écart avec l'instant idéal).
- Démarrage au temps 0 : `F2 00 00` (Song Position = 0) puis `FA` (Start). Reprise ailleurs (hôte qui démarre à la
  mesure 3, horloge activée en cours de lecture) : Song Position à la double-croche suivante (`F2 lsb msb`, en
  doubles-croches) puis `FB` (Continue), le premier tick tombant sur cette double-croche.
- Arrêt : `FC`. Saut de l'hôte pendant la lecture (boucle, repositionnement) : `FC`, Song Position, `FB`.
- Dans un hôte, l'horloge suit le transport de l'hôte (comme le séquenceur) ; seul (application autonome,
  navigateur), elle suit le transport interne et le tempo.

---

## 4. Pas de note bloquée

Chaque note envoyée est mémorisée avec **son** numéro et **son** canal ; le note-off reprend toujours ceux de la
note-on, même si entre-temps le canal, la transposition, la tessiture, l'accordage ou le mode de hauteurs ont changé.
Les notes d'une piste sont relâchées quand sa destination, son canal, sa transposition ou sa tessiture changent ;
toutes le sont à l'arrêt du transport, au changement de mode de hauteurs ou de plage de bend, au « All off » de
l'interface, et au changement de sortie dans le navigateur (plus `CC 123`/`CC 120` sur les 16 canaux de l'ancienne
sortie, et à la fermeture de la page). Une piste qui passe en « MIDI » laisse sa voix interne finir sa résonance
puis cesse de la calculer.

---

## 5. Plugin et application autonome

- Le plugin déclare une sortie MIDI (`producesMidi`) : dans l'hôte, routez la piste de Pénombre vers les instruments
  (filtrage par canal). Les événements sont placés à l'échantillon près dans le bloc.
- Application autonome : *Options* → *Audio/MIDI Settings* → sortie MIDI. Le lecteur JUCE envoie les messages d'un
  bloc dès qu'il est calculé (gigue d'au plus un bloc audio).
- Protocole interface : `midiResync` (renvoie la configuration MPE et oublie les touches réaccordées).

## 6. Navigateur (Web MIDI)

Le moteur tourne dans l'AudioWorklet, où Web MIDI n'existe pas. Chemin retenu :

1. Après chaque bloc de 128 échantillons, le worklet lit la sortie MIDI du moteur (`pnb_midi_pack` : suite de
   `[décalage u16][longueur u16][octets]`) et l'horodate avec la trame audio (`currentFrame` + position).
2. Il poste `{ type: 'midi', sr, chunks: [{ f, b }] }` au fil principal (seulement si une sortie est choisie :
   message `midiOut`).
3. Le fil principal convertit le temps audio en temps `performance.now()` avec `AudioContext.getOutputTimestamp()`
   (`performanceTime + (t − contextTime) × 1000`) : l'événement part quand le son correspondant sort réellement des
   haut-parleurs (latence de sortie compensée), plus un décalage réglable (`PNB_MIDI.latency(ms)`, −200..500 ms) pour
   la latence du synthé externe. Il l'envoie par `MIDIOutput.send(data, timestamp)` ; un événement déjà en retard part
   immédiatement.
4. Avant toute demande d'accès, la page vérifie `document.permissionsPolicy.allowsFeature('midi')` (la page tourne
   aussi dans un iframe sandboxé où le MIDI est interdit) ; le SysEx n'est demandé que pour le mode MTS.

API pour l'interface (`web/app.js`, bloc *TUNING & MIDI OUT*) :

```js
PNB_MIDI.supported()        // Web MIDI disponible et autorisé
PNB_MIDI.list()             // [{ id, name, manufacturer }]
PNB_MIDI.select(id | null)  // sortie choisie (mémorisée dans localStorage), renvoie true si ouverte
PNB_MIDI.selected()
PNB_MIDI.latency(ms?)       // compensation supplémentaire
await PNB_MIDI.enableSysex()
// événements DOM : 'pnb-midi-outputs' (branchement / débranchement)
```

---

## 7. Limites connues

- MPE : toutes les pistes partagent la zone (le canal de piste est ignoré) ; pour séparer des instruments
  microtonaux, utilisez MTS SysEx (un canal par piste) ou *Touches* + MTS-ESP.
- MTS SysEx s'adresse au programme d'accord 0 de tous les canaux : deux pistes vers deux synthés différents sur la
  même sortie partagent la table (sans conflit, grâce aux touches voisines).
- La Song Position est émise en doubles-croches : une reprise peut attendre jusqu'à une double-croche.
- Le mode *Touches* ne transmet que les touches 0..127.
