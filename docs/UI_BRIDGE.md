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
| `preview` | `track` | ce que l'écran veut voir venir : 0..5 = les notes que la piste va jouer (page PATTERN), 6 = les accords de la progression (page HARMONY), −1 = rien. Le moteur répond par `preview` dans la trame `ui`, puis à chaque changement de réglage ou de fenêtre |
| `expr` | `t`, `n`, `p`, `tm`, `b` | expression par note : pression 0..1, timbre 0..1 (0,5 neutre), bend en demi-tons |
| `bow` | `t`, `active`, `speed`, `pos`, `pressure` | main sur l'instrument (page VOICE des cordes) : vitesse du geste, point de contact, force, tous 0..1 |
| `drone` | `t`, `on` | bourdon : la piste tient les notes de l'accord en cours |
| `bass` | `src`, `dst` | demande d'extraction de basse ; le moteur répond `bass` |
| `tuningImport` | `scl`, `kbm?`, `name?` | importe une gamme Scala (docs/TUNING.md) ; texte UTF-8 : **chaînes** dans le plugin, **`Uint8Array`** pour le worklet ; le moteur répond `tuning` (avec `error` en cas d'échec). Le plugin sélectionne l'entrée « Importé (Scala) » et applique la référence du .kbm ; dans le navigateur, c'est l'interface qui le fait (champ `imported.suggest`) |
| `tuningOpen` | — | **plugin** : ouvre le sélecteur de fichiers natif (.scl, .kbm) puis importe |
| `tuningClear` | — | oublie la gamme importée |
| `midiOut` | `on` | **worklet** : une sortie Web MIDI est choisie ; le worklet transmet alors la sortie MIDI du moteur (`midi`) et renvoie la configuration MPE / les accords MTS |
| `midiResync` | — | la sortie MIDI a changé : configuration MPE renvoyée, touches MTS oubliées, position de l'horloge renvoyée |
| `update` | `action` (`check`, `install`, `skip`, `auto` + `on`) | **plugin et application** : menu À propos / mises à jour (clic sur PÉNOMBRE) ; voir `plugin/src/Updater.h` |
| `openUrl` | `url` | **plugin et application** : ouvre une page du projet (site, dépôt GitHub) dans le navigateur du système |
| `impulse` | `slot`, `L`, `R` (`Float32Array`), `sr` | **navigateur** : réponse impulsionnelle décodée (`decodeAudioData`) du fichier `layout.impulses[slot]`, transférée au worklet ; le plugin charge les siennes lui-même |
| `uiState` | `presets: [p0 … p5]` | **plugin** : le preset de chaque piste, `{e: id du moteur, p: nom du preset}` ou `null` ; gardé dans l'état de la session (attribut `uiPresets`) et renvoyé dans `state` |

## Moteur → interface

| type | champs | sens |
|---|---|---|
| `layout` | `json` (chaîne) **ou** `bytes` (UTF-8, worklet) | `pnb::layoutJson(engine)` : `version` (core/src/Version.h), paramètres (avec `primary` = emplacement 0..7 dans la première couche du moteur), `macros` (`[macro, cible, profondeur]`), offsets des pistes (`tracks: [{seq, mix, eng: [8], vfx}]`, `vfx` = premier effet de voix), LFO, `engines` (moteurs et presets, voir plus bas), scènes, `impulses` (`[{file, name, kind}]`, kind 0 = lieu d'Espace, 1 = corps ; l'indice est le `slot`) |
| `state` | `values: [v0, v1, …]`, `mods: [[lfo, i, amt], …]`, `presets?` | **plugin** : état complet, après `hello` et après chaque `setStateInformation` ; `presets` : le preset de chaque piste (voir `uiState`) |
| `params` | `list: [[i, v], …]` | **plugin** : paramètres modifiés par l'hôte (automation, preset) depuis la dernière trame |
| `ui` | `frame: [float × kUiFrameSize]`, `mods: [v, …]` (même ordre que `watch`), `chords?` (chaîne JSON, si changé), `preview?` (flottants, si changé ; format plus bas) | ~30 à 45 trames/s ; format de `frame` : `Engine::uiFrame` |
| `bass` | `json` (chaîne) **ou** `bytes` | `[[i, plain], …]` : valeurs **brutes** à appliquer |
| `tuning` | `json` (chaîne) **ou** `bytes` | `pnb::tuningJson` : après `hello`, à chaque changement d'accordage, de tonique, de gamme, de dosage, de diapason, d'import ou d'état MTS-ESP. Champs : `index`, `name`, `desc`, `family`, `degree` (accordage à degrés), `steps` (touches par période), `period` (cents), `tonic`, `tonicHz`, `cents[steps]`, `mode[]` (décalages de touches depuis la tonique), `modeName`, `fixedMode`, `minor`, `registers[9]` (touche de la tonique pour Octave 0..8 : touche = `registers[o] + mode[i] + steps·k`), `pitches[]` (hauteurs accordées de la gamme au registre 4, puis la tonique une période plus haut), `imported` (`null` ou `{name, steps, period, kbm, suggest?: {tonic, diapason}}`), `error`, `mts` (0 aucun, 1 suit un maître, 2 maître) |
| `update` | `info` (objet) | état du service de mise à jour : `state` (`idle`, `checking`, `uptodate`, `available`, `downloading`, `opening`, `opened`, `error`), `current`, `latest`, `notes`, `page`, `site`, `size`, `progress`, `error`, `manual`, `auto`, `lastCheck`, `canInstall` ; après `hello` et à chaque changement |
| `midi` | `sr`, `chunks: [{ f, b }]` | **worklet** (si `midiOut` actif) : sortie MIDI de chaque bloc ; `f` = trame audio du début du bloc, `b` = `Uint8Array` de `[décalage u16 LE][longueur u16 LE][octets]…` (docs/MIDI.md § 6) |

## Aperçu `preview` (`Engine::preview`, au plus `kPreviewSize` flottants)

`[0]` piste demandée (6 = accords) · `[1]` premier temps de la fenêtre · `[2]` durée en temps · `[3]` nombre de notes, puis quatre
valeurs par note : début (relatif à la fenêtre), durée, hauteur (MIDI accordée, fractionnaire), vélocité.

- La fenêtre est la phrase en cours : 2 mesures, 4 si le pas dure un temps ou plus, 8 s'il dure trois temps ou plus. Pour les
  accords : tout le cycle.
- Les notes viennent du vrai séquenceur (`Sequencer::setTap`), avec les mêmes tirages au sort : ce qui est montré est ce qui
  sera joué (`tests/test_preview.cpp`). Les valeurs sont celles des boutons, sans les LFO ; le silence (*mute*) est ignoré.
- Accords : vélocité 1 = fondamentale, 0,6 = autre note ; +2 si l'accord est une mutation.
- Le calcul se fait par tranches à la fin de `process()`, seulement quand un réglage ou la fenêtre change (environ 1 % du
  temps réel dans le pire cas mesuré).

## Trame `frame` (`Engine::uiFrame`, `kUiFrameSize` = 512 flottants)

- `[0]` accord courant · `[1]` nombre d'accords · `[2]` temps (beats) · `[3]` crête master · `[4..7]` LFO 1-4 (−1..1)
- `[8 + 8·t …]` pour chaque piste : pas, longueur du cycle, activité, crête, dernière note (hauteur accordée, fractionnaire), bits du motif 0-23, 24-47, 48-63
- `[56]` rapport de vitesse de la bande · `[57]` boucle active · `[58]` lecture · `[59]` tempo · `[60]` pistes en bourdon (masque de bits)
- `[61]` réponses impulsionnelles chargées · `[62]` Espace : 0 = pas encore de lieu, 1 = prêt, 2 = noyau en (re)construction
- `[64 … 319]` oscilloscope (256 échantillons, déclenché sur front montant) de la piste `view`
- `[320 …]` 48 dernières notes de la piste `view` : début, fin (beats relatifs à maintenant ; 1e6 si tenue), hauteur (note MIDI fractionnaire, accordée), vélocité

## Moteurs, presets et effets de voix

- `layout.engines[e]` (ordre du choix « Engine », docs/MOTEURS_V2.md) : `id` (`piano`, `strings`, … : préfixe des
  paramètres `tN.<id>.*`), `name` (anglais, tel que dans les choix), `presets: [{name, category, description,
  values: [[id, valeur brute], …]}]` (`core/src/presets/Preset.h`). Les `id` sont relatifs à la piste : `x` →
  `tN.<id>.x`, `vfx.x` → `tN.vfx.x`, `mix.x` → `tN.mix.x`.
- **Appliquer** le preset `k` du moteur `e` sur la piste `t` (`core/src/presets/PresetApply.h`, même calcul dans
  `app.js`) : `tN.mix.engine` = `e`, tous les paramètres du moteur (macros comprises, de `tracks[t].eng[e]` jusqu'au
  moteur suivant ou à `tracks[t].vfx`) et les 16 effets de voix `tN.vfx.*` à leur défaut, puis les valeurs du preset
  (bornées ; un id inconnu est ignoré, `console.debug`). L'interface envoie le tout par **un** message `params` :
  le plugin notifie l'hôte (automation, annulation) comme pour un geste sur un encodeur.
- L'interface retient le preset de chaque piste (`S.presets[t] = {e, p}`) : `localStorage` (navigateur), message
  `uiState` puis état de la session (plugin). Le chemin de la page VOICE l'affiche : `T2 ▸ PIANO ▸ FELT LULLABY ▾`,
  suivi de `*` dès que le son diffère des valeurs du preset (paramètres du moteur, effets de voix, valeurs `mix.*`
  qu'il fixe). Sans preset retenu, le premier preset dont les valeurs correspondent exactement est affiché.
  Changer de moteur depuis l'interface applique le premier preset du nouveau moteur (pour une basse extraite :
  le premier preset dont la catégorie ou le nom contient « bass »).
- Une **scène** peut nommer des presets (`Scene::presets` : piste, id du moteur, nom) : `scenes[s].values` contient
  déjà leurs valeurs (puis celles de la scène), `scenes[s].presets = [[t, e, k], …]` dit à l'interface quel preset
  afficher pour chaque piste.
- **Effets de voix** (`tN.vfx.*`, ordre `VfxP` de `core/src/fx/voice/VoiceFx.h`, docs/VOICE_FX.md) : page VOICE,
  banque `FX` (Reverb, Decay, Reverb mix, Size, Chorus, Chorus depth, Colour, Colour amount) après `MACROS`, et
  section `FX` du DETAIL pour les huit autres.

## Touches et hauteurs

Les notes envoyées par l'interface (`noteOn`, `noteOff`, `expr`) sont des **touches** (docs/TUNING.md) : une note MIDI
dans les accordages à 12 cases, un pas de l'accordage dans les accordages à degrés (la touche `registers[4]` est la
tonique). Un nombre entier passe d'abord par la table .kbm d'une gamme importée (une touche muette ne joue pas). Le
moteur renvoie des **hauteurs** (trame `ui`, champ `pitches` de `tuning`).

## Fonctions JavaScript (bloc *TUNING & MIDI OUT* de `app.js`)

- `window.PNB_TUNING` : `info()`, `open()`, `importFiles(fileList)`, `importText(scl, kbm, name)`, `clear()` ; événement
  DOM `pnb-tuning` (détail = objet `tuning`). Le glisser-déposer de `.scl`/`.kbm` sur la page importe.
- `window.PNB_MIDI` (navigateur) : `supported()`, `list()`, `select(id)`, `selected()`, `latency(ms)`, `enableSysex()` ;
  événement DOM `pnb-midi-outputs`. Voir docs/MIDI.md.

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
