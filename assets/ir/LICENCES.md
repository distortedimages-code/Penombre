# Réponses impulsionnelles — sources et licences

Every file in this folder is derived from a measured impulse response published under a licence that allows commercial use and redistribution: **CC BY 4.0** (attribution required) or the **MIT License** (notice reproduced below). The derived files are distributed under the same licence as their source. Processing (reproducible with `tools/ir/prepare.py`, which downloads every source and checks its SHA-256): channel selection or B-format decoding to two virtual supercardioids at ±60°, resampling to 48 kHz, onset trim, end at the noise floor, tails longer than the cap shortened with a decaying gain envelope, fade-out, high-pass, loudness normalisation, 16-bit TPDF-dithered FLAC. Instrument bodies are force-to-pressure or force-to-acceleration transfer functions converted to impulse responses (see each entry). Changes were made; the authors and publishers do not endorse Pénombre.

| File | Name | Length | Source | Licence |
|---|---|---|---|---|
| `sauna.flac` | Sauna | 0.12 s | [Dataset of sauna impulse responses (Zenodo 10.5281/zenodo.14851522)](https://zenodo.org/records/14851522) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `escalier.flac` | Escalier | 1.87 s | [Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)](https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/) | [MIT](https://opensource.org/licenses/MIT) |
| `classe.flac` | Salle de classe | 0.79 s | [Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)](https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/) | [MIT](https://opensource.org/licenses/MIT) |
| `salon.flac` | Salon de musique | 2.33 s | [Open Database of Spatial Room Impulse Responses at Detmold University of Music (Zenodo 10.5281/zenodo.4116247)](https://zenodo.org/records/4116247) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `grotte.flac` | Grotte | 1.35 s | [Creswell Crags](https://www.openair.hosted.york.ac.uk/?page_id=441) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `tunnel.flac` | Tunnel | 4.00 s | [Innocent Railway Tunnel](https://www.openair.hosted.york.ac.uk/?page_id=525) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `concert.flac` | Salle de concert | 1.75 s | [Jack Lyons Concert Hall](https://www.openair.hosted.york.ac.uk/?page_id=571) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `chapelle.flac` | Chapelle | 5.00 s | [Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)](https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/) | [MIT](https://opensource.org/licenses/MIT) |
| `reacteur.flac` | Hall du réacteur | 5.00 s | [R1 Nuclear Reactor Hall](https://www.openair.hosted.york.ac.uk/?page_id=626) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `cathedrale.flac` | Cathédrale | 5.00 s | [York Minster](https://www.openair.hosted.york.ac.uk/?page_id=797) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `mausolee.flac` | Mausolée | 5.00 s | [Hamilton Mausoleum](https://www.openair.hosted.york.ac.uk/?page_id=502) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `ressort.flac` | Ressort | 4.00 s | [Slinky IR](https://www.openair.hosted.york.ac.uk/?page_id=652) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `guitare_torres.flac` | Guitare Torres | 0.30 s | [Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)](https://zenodo.org/records/4604577) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `guitare_carton.flac` | Guitare carton | 0.30 s | [Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)](https://zenodo.org/records/4604577) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `guitare_romantique.flac` | Guitare romantique | 0.30 s | [Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)](https://zenodo.org/records/4604577) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `guitare_flamenca.flac` | Guitare flamenca | 0.30 s | [Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)](https://zenodo.org/records/4604577) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `ukulele.flac` | Ukulélé | 0.25 s | [Data and code for: Vibroacoustic reproducibility of 3D-printed PLA+ and wood soundboards for ukuleles (Zenodo 10.5281/zenodo.24480321)](https://zenodo.org/records/24480321) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `rabab.flac` | Rabâb | 0.30 s | [Bridge admittance measurements of a Moroccan rabāb (Zenodo 10.5281/zenodo.10079910)](https://zenodo.org/records/10079910) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |

## Details and attribution

### `sauna.flac` — Sauna

- **What**: Finnish sauna lined with wood, Aalto University (Espoo): near and far microphones as left and right, first measurement of the session.
- **Collection**: Dataset of sauna impulse responses (Zenodo 10.5281/zenodo.14851522)
- **Source page**: <https://zenodo.org/records/14851522>
- **Authors**: Karolina Prawda, Arttu Pitkänen, Sebastian J. Schlecht (Aalto University)
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: K. Prawda, A. Pitkänen, S. J. Schlecht, Dataset of sauna impulse responses, Zenodo, 2024/2025, doi:10.5281/zenodo.14851522, CC BY 4.0.

### `escalier.flac` — Escalier

- **What**: Stairwell, RWTH Aachen, binaural (dummy head), position 1, azimuth 90 degrees.
- **Collection**: Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)
- **Source page**: <https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/>
- **Authors**: Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant, Peter Vary
- **Licence**: [MIT](https://opensource.org/licenses/MIT)
- **Attribution**: Copyright (c) 2011 RWTH Aachen University, Institute of Communication Systems and Data Processing (IND), Marco Jeub — MIT License (full text below).

### `classe.flac` — Salle de classe

- **What**: Lecture room with parquet floor and wooden tables (10.8 x 10.9 x 3.15 m), RWTH Aachen, two omni microphones 17 cm apart.
- **Collection**: Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)
- **Source page**: <https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/>
- **Authors**: Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant, Peter Vary
- **Licence**: [MIT](https://opensource.org/licenses/MIT)
- **Attribution**: Copyright (c) 2011 RWTH Aachen University, Institute of Communication Systems and Data Processing (IND), Marco Jeub — MIT License (full text below).

### `salon.flac` — Salon de musique

- **What**: Brahmssaal, chamber music hall (about 100 seats) of the Detmold University of Music, dummy head, row 6.
- **Collection**: Open Database of Spatial Room Impulse Responses at Detmold University of Music (Zenodo 10.5281/zenodo.4116247)
- **Source page**: <https://zenodo.org/records/4116247>
- **Authors**: Sebastià V. Amengual Garí, Banu Sahin, Dusty Eddy, Malte Kob
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: S. V. Amengual Garí, B. Sahin, D. Eddy, M. Kob, Open Database of Spatial Room Impulse Responses at Detmold University of Music, AES 149th Convention, 2020; Zenodo doi:10.5281/zenodo.4116247, CC BY 4.0.

### `grotte.flac` — Grotte

- **What**: Robin Hood's Cave, Creswell Crags (limestone gorge, Derbyshire / Nottinghamshire), inside the cave, B-format decoded to two virtual supercardioids.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=441>
- **Authors**: Francis Stevens, Joe Rees-Jones
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York — Francis Stevens, Joe Rees-Jones

### `tunnel.flac` — Tunnel

- **What**: Innocent Railway Tunnel, Edinburgh (517 m, 1831), middle of the tunnel, B-format decoded to two virtual supercardioids.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=525>
- **Authors**: Audiolab, University of York
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York

### `concert.flac` — Salle de concert

- **What**: Jack Lyons Concert Hall, University of York, listener position 1, B-format decoded to two virtual supercardioids.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=571>
- **Authors**: Audiolab, University of York
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York

### `chapelle.flac` — Chapelle

- **What**: Aula Carolina, Aachen (former church, 570 m2, high ceiling), binaural (dummy head), position 3.
- **Collection**: Aachen Impulse Response (AIR) database v1.4 (IKS, RWTH Aachen University)
- **Source page**: <https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/>
- **Authors**: Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant, Peter Vary
- **Licence**: [MIT](https://opensource.org/licenses/MIT)
- **Attribution**: Copyright (c) 2011 RWTH Aachen University, Institute of Communication Systems and Data Processing (IND), Marco Jeub — MIT License (full text below).

### `reacteur.flac` — Hall du réacteur

- **What**: R1 nuclear reactor hall, KTH Stockholm (concrete hall 25 m underground), ORTF pair.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=626>
- **Authors**: Dr. Damian T. Murphy
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York — Dr. Damian T. Murphy

### `cathedrale.flac` — Cathédrale

- **What**: York Minster (gothic cathedral), ORTF pair; the 7.5 s tail is shortened to 5 s.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=797>
- **Authors**: Audiolab, University of York
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York

### `mausolee.flac` — Mausolée

- **What**: Hamilton Mausoleum, Scotland (stone, octagonal dome, one of the longest reverberations of any building), ORTF pair; the 14 s tail is shortened to 5 s.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=502>
- **Authors**: Dr. Damian T. Murphy
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York — Dr. Damian T. Murphy

### `ressort.flac` — Ressort

- **What**: A stretched Slinky toy spring (mono, dispersive 'spring reverb' chirps); low-frequency tail shortened.
- **Collection**: OpenAIR — Open Acoustic Impulse Response Library (Audiolab, University of York)
- **Source page**: <https://www.openair.hosted.york.ac.uk/?page_id=652>
- **Authors**: Audiolab, University of York
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: www.openairlib.net — Audiolab, University of York

### `guitare_torres.flac` — Guitare Torres

- **What**: Antonio de Torres guitar, Sevilla 1859 (Museu de la Música de Barcelona, inv. 626): impact at the bridge centre -> near-field microphones treble / bass side, deconvolved by the hammer force.
- **Collection**: Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)
- **Source page**: <https://zenodo.org/records/4604577>
- **Authors**: Robert Mores (HAW Hamburg)
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: Robert Mores, Archive for the acoustical documentation of classical Spanish guitars..., Zenodo, 2021, doi:10.5281/zenodo.4604577, CC BY 4.0.

### `guitare_carton.flac` — Guitare carton

- **What**: Antonio de Torres guitar with papier-mache back and sides, Sevilla 1862 (Museu de la Música de Barcelona, inv. 625), built to show that the soundboard makes the sound; same method.
- **Collection**: Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)
- **Source page**: <https://zenodo.org/records/4604577>
- **Authors**: Robert Mores (HAW Hamburg)
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: Robert Mores, Archive for the acoustical documentation of classical Spanish guitars..., Zenodo, 2021, doi:10.5281/zenodo.4604577, CC BY 4.0.

### `guitare_romantique.flac` — Guitare romantique

- **What**: Josef Pagés romantic guitar, Cádiz 1806 (Museu de la Música de Barcelona, inv. 452), same method.
- **Collection**: Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)
- **Source page**: <https://zenodo.org/records/4604577>
- **Authors**: Robert Mores (HAW Hamburg)
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: Robert Mores, Archive for the acoustical documentation of classical Spanish guitars..., Zenodo, 2021, doi:10.5281/zenodo.4604577, CC BY 4.0.

### `guitare_flamenca.flac` — Guitare flamenca

- **What**: Faustino Conde flamenca negra, Madrid 1964, same method.
- **Collection**: Archive for the acoustical documentation of classical Spanish guitars, flamenco guitars and romantic guitars — bridge mobility (Zenodo 10.5281/zenodo.4604577)
- **Source page**: <https://zenodo.org/records/4604577>
- **Authors**: Robert Mores (HAW Hamburg)
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: Robert Mores, Archive for the acoustical documentation of classical Spanish guitars..., Zenodo, 2021, doi:10.5281/zenodo.4604577, CC BY 4.0.

### `ukulele.flac` — Ukulélé

- **What**: Complete ukulele with an Engelmann spruce soundboard (control instrument 'hybrid'): measured radiativity |p/F| at 0.6 m, 67.5 and 112.5 degrees, turned into minimum-phase impulse responses.
- **Collection**: Data and code for: Vibroacoustic reproducibility of 3D-printed PLA+ and wood soundboards for ukuleles (Zenodo 10.5281/zenodo.24480321)
- **Source page**: <https://zenodo.org/records/24480321>
- **Authors**: Sebastián Labraña, Ayelen Gajardo, Víctor Correa, Carolina Espinoza (LAÚD, Universidad de Chile)
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: Labraña, Gajardo, Correa, Espinoza, Vibroacoustic reproducibility of 3D-printed PLA+ and wood soundboards for ukuleles — data, Zenodo, 2026, doi:10.5281/zenodo.24480321, CC BY 4.0.

### `rabab.flac` — Rabâb

- **What**: Moroccan rabāb (walnut body, goatskin top, Fès 2015): averaged bridge accelerance (impact hammer, mdw Vienna), turned into an impulse response.
- **Collection**: Bridge admittance measurements of a Moroccan rabāb (Zenodo 10.5281/zenodo.10079910)
- **Source page**: <https://zenodo.org/records/10079910>
- **Authors**: Thilo Hirsch, Alexander Mayer
- **Licence**: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Attribution**: T. Hirsch, A. Mayer, Bridge admittance measurements of a Moroccan rabāb, Zenodo, 2023, doi:10.5281/zenodo.10079910, CC BY 4.0.

## MIT License of the AIR database (files `escalier.flac`, `classe.flac`, `chapelle.flac`)

```
MIT License

Copyright (c) 2011 RWTH Aachen University
              Institute of Communication Systems and Data Processing (IND)
              https://www.iks.rwth-aachen.de/forschung/tools-downloads/databases/aachen-impulse-response-database/
              Marco Jeub, jeub@ind.rwth-aachen.de

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Sources considered and rejected

- MIT IR Survey (Traer & McDermott 2016): no licence stated by the authors on the download page or in the archive (mirrors claim CC BY 4.0, but the primary source does not) — not used.
- EchoThief (Chris Warren): "For commercial licensing, please contact innovation@sdsu.edu" — not free for commercial use.
- C4DM Room IR dataset (Queen Mary): CC BY-NC — non-commercial.
- MicIRP (vintage microphones): CC BY-SA — share-alike, and not spaces.
- OpenAIR spaces whose licence could not be confirmed from their page (e.g. Koli National Park forest, St Patrick's Church Patrington): not used. The OpenAIR site certificate had expired at the time of writing; the licences of the spaces used were confirmed from their pages through a search engine (each page states "licensed under a Creative Commons Attribution 4.0 International License").
- Samplicity (Bricasti M7 captures): recordings of a commercial hardware unit — not used.
- Voxengo, Fokke van Saane, Freesound: not evaluated in depth (their hosts were not reachable from the build environment, and the OpenAIR / AIR / Zenodo sources already covered the needs with clear licences).
