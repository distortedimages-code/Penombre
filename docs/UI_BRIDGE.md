# Pont interface ↔ moteur

L'interface « Instrument » (HTML/CSS/JS, dossier `web/`) est la même pour la version navigateur et pour le plugin.

- **Navigateur** : `app.js` dialogue avec `worklet.js`, qui fait tourner le moteur WebAssembly, par `port.postMessage`.
- **Plugin** : le plugin affiche les mêmes fichiers dans un `juce::WebBrowserComponent`.
  - Interface vers moteur : `window.__JUCE__.backend.emitEvent('pnb', msg)`, reçu en C++ par `Options::withEventListener("pnb", …)`.
  - Moteur vers interface : `emitEventIfBrowserIsVisible("pnb", var)`, reçu en JS par `window.__JUCE__.backend.addEventListener('pnb', fn)`.

Tous les messages sont des objets `{ type, ... }`. Les valeurs de paramètres sont **normalisées 0..1**, sauf indication contraire, et identifiées par leur **index** dans `ParamLayout`.

## Interface → moteur

| type | champs | effet |
|---|---|---|
| `hello` | — | l'interface est prête ; le moteur répond `layout`, puis `state` (plugin) |
| `param` | `i`, `v` | fixe le paramètre `i` à la valeur normalisée `v` |
| `params` | `list: [[i, v], …]` | plusieurs paramètres |
| `gesture` | `i`, `on` | début/fin d'un geste (plugin : `beginChangeGesture` / `endChangeGesture` pour l'automation) |
| `noteOn` | `t`, `n`, `v` | note jouée au clavier sur la piste `t` (0..5), vélocité 0..1 |
| `noteOff` | `t`, `n` | |
| `allOff` | — | toutes les notes coupées |
| `mod` | `lfo`, `i`, `amt` | profondeur −1..1 du LFO `lfo` (0..3) sur le paramètre `i` ; 0 retire l'assignation |
| `clearMods` | — | retire toutes les assignations |
| `watch` | `list: [i, …]` | paramètres dont l'interface veut la valeur modulée à chaque trame |
| `view` | `track` | piste dont l'oscilloscope et l'historique de notes vont dans la trame |
| `expr` | `t`, `n`, `p`, `tm`, `b` | expression par note : pression 0..1, timbre 0..1 (0,5 neutre), bend en demi-tons |
| `bow` | `t`, `active`, `speed`, `pos`, `pressure` | main sur l'instrument (page BOW) : vitesse du geste, point de contact, force, tous 0..1 |
| `drone` | `t`, `on` | bourdon : la piste tient les notes de l'accord en cours |
| `bass` | `src`, `dst` | demande d'extraction de basse ; le moteur répond `bass` |
| `impulse` | `slot`, `L`, `R` (`Float32Array`), `sr` | **navigateur** : réponse impulsionnelle décodée (`decodeAudioData`) du fichier `layout.impulses[slot]`, transférée au worklet ; le plugin charge les siennes lui-même |

## Moteur → interface

| type | champs | sens |
|---|---|---|
| `layout` | `json` (chaîne) **ou** `bytes` (UTF-8, worklet) | `pnb::layoutJson(engine)` : paramètres, offsets des pistes, LFO, scènes, `impulses` (`[{file, name, kind}]`, kind 0 = lieu d'Espace, 1 = corps ; l'indice est le `slot`) |
| `state` | `values: [v0, v1, …]`, `mods: [[lfo, i, amt], …]` | **plugin** : état complet, après `hello` et après chaque `setStateInformation` |
| `params` | `list: [[i, v], …]` | **plugin** : paramètres modifiés par l'hôte (automation, preset) depuis la dernière trame |
| `ui` | `frame: [float × kUiFrameSize]`, `mods: [v, …]` (même ordre que `watch`), `chords?` (chaîne JSON, si changé) | ~30 à 45 trames/s ; format de `frame` : `Engine::uiFrame` |
| `bass` | `json` (chaîne) **ou** `bytes` | `[[i, plain], …]` : valeurs **brutes** à appliquer |

## Trame `frame` (`Engine::uiFrame`, `kUiFrameSize` = 512 flottants)

- `[0]` accord courant · `[1]` nombre d'accords · `[2]` temps (beats) · `[3]` crête master · `[4..7]` LFO 1-4 (−1..1)
- `[8 + 8·t …]` pour chaque piste : pas, longueur du cycle, activité, crête, dernière note, bits du motif 0-23, 24-47, 48-63
- `[56]` rapport de vitesse de la bande · `[57]` boucle active · `[58]` lecture · `[59]` tempo · `[60]` pistes en bourdon (masque de bits)
- `[61]` réponses impulsionnelles chargées · `[62]` Espace : 0 = pas encore de lieu, 1 = prêt, 2 = noyau en (re)construction
- `[64 … 319]` oscilloscope (256 échantillons, déclenché sur front montant) de la piste `view`
- `[320 …]` 48 dernières notes de la piste `view` : début, fin (beats relatifs à maintenant ; 1e6 si tenue), note MIDI, vélocité

## Réponses impulsionnelles (Espace, Corps)

Les fichiers `assets/ir/*.flac` (16 bits, 48 kHz, stéréo ; sources et licences : `assets/ir/LICENCES.md`) sont
listés par le moteur (`kImpulses`, `core/src/fx/ImpulseLibrary.h`, généré par `tools/ir/prepare.py`).

- **Navigateur** : `web/build.sh` les copie dans `dist/ir/`. Une fois la mise en page reçue, `app.js` les télécharge
  avec des URL relatives (`ir/<fichier>`, compatible avec une CSP stricte), les décode sur le fil principal
  (`AudioContext.decodeAudioData`, rééchantillonnage au taux du contexte) et les envoie un par un au worklet
  (`impulse`, tableaux transférés), le lieu en cours d'abord. Le worklet les recopie dans le tas WebAssembly et appelle
  `pnb_set_impulse(slot, L, R, frames, sr)`.
- **Plugin** : les fichiers sont intégrés (`juce_add_binary_data`, cible `PenombreImpulses`) et décodés par un fil de
  chargement au démarrage (`PenombreProcessor::loadImpulses`, `juce::FlacAudioFormat`).
- **Moteur** : `Engine::setImpulse()` (tout fil sauf le fil audio) copie, mesure la décroissance par bande et publie
  l'IR par un pointeur atomique. Les noyaux de convolution sont ensuite construits par petites tranches dans
  `Engine::process` (aucune allocation, coût borné par bloc), puis enchaînés en fondu.
