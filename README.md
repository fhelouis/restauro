# FCP RESTAURO

FCP RESTAURO, audio restoration with an assistant that cleans by itself, by Feliciano Chiriaco Plugins: an app built around the spectrum (Mac; Windows and Linux Beta), the same editor inside the DAW and 14 live modules (AU / VST3). C++ engine, web interface, Electron app.

Part of **Feliciano Chiriaco Plugins (FCP)** · https://felicianochiriaco.it/software-restauro.html · all FCP software: **FCP Factory** (https://felicianochiriaco.it/software-factory.html).

## License
GNU AGPL-3.0-only (see `LICENSE.txt`), with the additional terms of AGPL §7 (see `NOTICE.txt`): visible attribution to Feliciano Chiriaco; the names and logos FCP and FCP RESTAURO are not licensed as trademarks.

## Notes
- This repository contains the source code only, published without the private development history.
- Private services (license server, download storage, tester lists) are not included; release scripts that use them are omitted.
- Third-party SDKs (Steinberg VST3 SDK, WebView2 and the others listed below) are not included: download them as described in the project notes.
- The project notes below are in Italian.

---


**Feliciano Chiriaco Plugins** · restauro audio con un assistente AI: ascolta, riconosce il suono, misura i difetti,
prova le regolazioni sull'audio e costruisce da solo la catena. Quattordici moduli da rifinire a mano, con tutte le
funzioni di un assistente vocale come VoiceAssist (pause, livello, timbro, respiri, schiocchi) oltre al restauro tipo RX. Plugin AU e VST3
(macOS 11+, Apple Silicon e Intel; Windows e Linux in Beta), da mono a 7.1.4 e 16 canali. Licenza AGPL-3.0-only.

## La catena

In quest'ordine, con una sola latenza fissa (16096 campioni a 48 kHz, 335 ms; compensata dalla DAW: 85 ms di restauro
piu' 250 ms di anticipo di LEVEL e PAUSES, che devono sapere quando torna la voce). Il bypass passa
comunque dal motore, cosi' la latenza non cambia mai.

1. **Riparazione nel tempo** (`Repair.cpp`), modello AR stimato con Levinson, interpolazione LSAR (Cholesky a bande):
   - **CLIPPING**: riempimento cubico, poi 3 giri di (stima del modello, LSAR per tratto, vincolo sopra il livello di taglio).
   - **CLICKS**: residuo del modello normalizzato con una scala locale (mediana a blocchi), picco o 3 campioni su 5 sopra
     soglia, regione per isteresi, coda dei click lunghi seguita sull'energia acuta; due passate, poi nuova stima e
     nuova interpolazione di tutte le zone.
   - **CRACKLE**: come CLICKS con soglie piu' basse e grani corti, con una guardia sugli attacchi.
   - **MOUTH**: schiocchi di bocca con la stessa macchina, residuo da 14 a 6 volte la scala locale, fino a 2 ms, coda
     seguita finche' l'acuto torna quello di prima, attacchi veri lasciati stare.
2. **HUM** (`Hum.cpp`): demodulazione sincrona di ogni armonica con passabasso in cascata e PLL sulla piu' forte
   (segue la rete anche quando scivola), memoria che cresce da 0,1 a 1 s.
3. **Spettrale** (`Spectral.cpp`), STFT 2048·r con sovrapposizione 4:
   - **NOISE**: statistiche dei minimi (Martin, lisciatura fissa e correzione tarata) o profilo imparato (LEARN o
     assistente); guadagno OM-LSA di Cohen con probabilita' di assenza della voce, lisciatura fra i bin in dB.
   - **LESS ROOM**: coda stimata dal tempo di riverbero (Lebart), sottrazione con pavimento. Una nota ferma da 50 e 100 ms non
     e' una coda: le sue armoniche restano (prima calavano fino a 8 dB, adesso 0,5). Con stanze finte su voci vere la voce
     esce a -0,1 / -0,6 dB da quella pulita (prima fino a -3,3), le code scendono di 7-11 dB come prima.
   - **WIND**: fondo per bin = secondo valore piu' basso su 7 di P·f² (il vento scende di 12 dB/ott o piu', una voce ha
     buchi fra le armoniche), tarato con scarto 2,3; presenza misurata sotto 70 Hz rispetto alla voce; sottrazione sotto
     `windFreq`. Sulle armoniche della voce intonata si toglie al massimo 3 dB, e niente dove la voce esce di 8 dB.
     Vento finto (nessuna registrazione vera): pause -15 dB, errore dentro le parole -8,5 dB, voce pulita intatta (-55 dB);
     col vento piu' forte della voce una voce grave cala ancora di 3 dB sotto 160 Hz (meno di 1 dB con rumore o traffico).
   - **PLOSIVES**, **BREATH**, **ESSES**: decisioni sulle caratteristiche di ogni fotogramma (bassi, corpo, sibilanti,
     piattezza, centroide); ESSES abbassa tutta la esse insieme (niente lisp). BREATH abbassa di una quantita' fissa
     (REDUCE) o tiene il respiro BELOW dB sotto la voce intorno (fino a toglierlo), con FADE da 20 a 400 ms.
   - **TONE**: intonazione per fotogramma (pettine armonico 60-450 Hz) e voce/non voce; sui fotogrammi di voce misura
     corpo (sopra la fondamentale) e presenza (4-8 kHz) contro la zona 1-3 kHz e li riporta verso i valori di 10 voci
     vere (RECOVER LOWS / HIGHS); TAME BOOM taglia rimbombo e risonanze strette 60-600 Hz; LOW CUT a 18 dB/ott che segue
     la voce (0,7 della nota piu' bassa), fisso o spento. Banda tagliata (telefono, MP3) sotto 14 kHz: le alte si
     ricostruiscono copiando le armoniche verso l'alto (passi multipli di 4 bin, fase coerente).
4. **Dinamica** (`Dynamics.cpp`), 250 ms di anticipo, sulla voce riconosciuta dallo stadio spettrale:
   - **LEVEL**: volume K-pesato della voce (solo i fotogrammi di voce, o sopra EXCLUDE BELOW), media in dB con REACTION
     da 0,1 a 5 s, guadagno = STRENGTH x (obiettivo - volume) fino a +-15 dB, rampa che parte 30 ms prima della parola;
     obiettivo il volume medio dell'originale (MATCH) o un valore in LUFS. CATCH PEAKS: compressore veloce sui picchi
     (anticipo 5 ms). Tetto: alzando non porta mai un campione sopra -1,5 dBFS (o sopra il suo livello d'ingresso).
   - **PAUSES**: pausa = niente voce (o sotto una soglia) per almeno IGNORE SHORTER; la stanza scende di TURN DOWN (fino
     al silenzio) con FADE OUT dopo l'ultima parola e FADE IN prima della prossima, senza mai toccare l'inizio di una
     parola.
5. Uscita: MIX, OUTPUT, DELTA (solo quello che si toglie), ACTIVE. L'LFE passa solo ritardato.

Consumo con tutti i moduli accesi, stereo a 48 kHz: circa il 6 % di un core.

## L'assistente (`Assistant.cpp`)

1. **Cosa suona**: YAMNet (Google, Apache 2.0, nel computer, senza internet) sulle finestre ascoltate: parlato, canto,
   rap, musica, crepitio, ronzio, statico, stanza.
2. **Misure**: profilo del rumore (pause, o minimo per bin con correzione tarata se la voce non si ferma mai), creste
   tagliate, click e grani (con lo stadio di riparazione), ronzio (Welch), RT60, esse, scoppi, respiri, schiocchi,
   timbro e banda (TONE in sola misura), quanto il volume va su e giu' e quanto tempo e' pausa.
   Vento: si misura quanto toglierebbe WIND (sopra -18 dB del totale: c'e'); il resto si misura gia' senza vento.
   Musica con la voce: nell'editor propone VOICE ONLY; con DIALOGUE scelto a mano la isola da solo e poi riascolta.
3. **Scopo**: AUTO lo deduce (DIALOGUE, VOCALS, MUSIC, ARCHIVE); con lo scopo cambiano moduli e limiti.
4. **Prove sull'audio**: ogni regolazione candidata passa nel motore; si tiene la piu' forte che non abbassa il corpo
   del suono (ottave 125 Hz - 4 kHz nei passaggi forti, al netto del rumore stimato): la voce non deve mai calare.
   Per il parlato accende anche MOUTH, TONE, LEVEL (se il volume va su e giu' piu' di 6 dB) e PAUSES (se c'e' fondo);
   timbro, livello e pause restano fuori dalla misura della perdita, perche' cambiano il suono di proposito.

Nel plugin: LISTEN copia l'ingresso in un buffer gia' pronto (fino a 20 s), l'analisi gira in un thread a parte,
APPLY passa la catena alla DAW come un cambio dell'utente (automazione e annulla funzionano). Il profilo del rumore
resta nello stato del progetto.

## Comandi

Id stabili (`build/restauro params` li elenca tutti):

| modulo | id |
|---|---|
| uscita | `active`, `delta`, `mix`, `output` |
| CLIPPING | `clipOn`, `clipLevel` |
| CLICKS | `clickOn`, `clickSens`, `clickWidth` |
| CRACKLE | `crackOn`, `crackSens` |
| HUM | `humOn`, `humFreq`, `humHarm`, `humAmount` |
| PLOSIVES | `plosOn`, `plosSens`, `plosFreq`, `plosRange` |
| WIND | `windOn`, `windSens`, `windRed`, `windFreq` |
| NOISE | `noiseOn`, `noiseRed`, `noiseThresh`, `noiseSmooth`, `noiseMode` (0 adattivo, 1 profilo) |
| LESS ROOM | `verbOn`, `verbRed`, `verbTime` |
| MOUTH NOISE | `mouthOn`, `mouthSens` |
| BREATHS | `breathOn`, `breathSens`, `breathRed`, `breathMode` (0 REDUCE, 1 BELOW VOICE), `breathBelow` (50 = tolti), `breathFade` |
| ESSES | `essOn`, `essThresh`, `essRange`, `essSplit` |
| TONE | `toneOn`, `toneLows`, `toneHighs`, `toneBoom`, `toneCut` (0 segue la voce, 1 fisso, 2 spento), `toneCutFreq` |
| STEADY LEVEL | `levelOn`, `levelStrength`, `levelSpeed`, `levelPeaks`, `levelGate` (0 auto, 1 sotto), `levelGateDb`, `levelTarget` (0 come l'originale, 1 LUFS), `levelLufs` |
| PAUSES | `pauseOn`, `pauseDetect` (0 voce, 1 soglia), `pauseThresh`, `pauseDepth` (-80 = silenzio), `pauseMin`, `pauseFadeOut`, `pauseFadeIn` |

## Uso

```
make            # build/restauro (riga di comando)
make test       # prove del motore (click, crepitio, tagli, ronzio, rumore, riverbero, voce, schiocchi, timbro, livello, pause, assistente)
make plugin-test
make plugins    # build/plugins/FCP RESTAURO.component e .vst3 (con il modello YAMNet)
build/restauro render IN.wav OUT.wav [--preset "Dialogue cleanup"] [--noiseOn 1 --noiseRed 14 ...] [--bits 24]
build/restauro assist IN.wav [OUT.wav] [--intent auto|dialogue|vocals|music|archive] [--strength 0|1|2] [--json]
build/restauro params | presets
```

Le prove del motore usano una voce vera se c'e' (`RESTAURO_VOICE`, oppure la voce di GEDEM in `_LAVORO`), altrimenti
una voce sintetica. Il modello YAMNet si cerca in `RESTAURO_MODEL`, accanto al programma, in `../models`, nelle
Resources del plugin e nelle cartelle dati di RESTAURO e PRECISION.

## Editor (`editor/`, dal 12/12/2026)

App a se' (Electron) per lavorare in differita guardando lo spettro. I calcoli stanno in `editor/service/EditService.cpp`
(comandi e risposte JSON), usato dal servizio nativo `restaurod` dell'app (uno per ogni file aperto) e dal plugin; documento,
selezioni e cronologia in `engine/src/Edit.cpp`.

- **Piu' file e piu' finestre**: ogni file e' una scheda (OPEN ne accetta tanti insieme), Cmd+N apre un'altra finestra. Confronto:
  C mette due file uno sotto l'altro, X passa dall'uno all'altro continuando a suonare dallo stesso punto.
- **Colori**: piu' forte = sempre piu' chiaro; la luminosita' percepita (L di OKLab) cresce in linea retta coi dB. Tre mappe
  (PATINA, EMBER, GREY), DARK / LIGHT / AUTO o trascinando la barra dei colori; la stessa taratura per tutti i file aperti.
  `python3 tests/colori.py` controlla che ogni colore corrisponda ai dB veri (entro 1,3 dB da 60 Hz a 12 kHz).

- Sonogramma a due risoluzioni (FFT lunga sotto i 350-900 Hz, corta sopra), 0 dB = sinusoide a fondo scala; scala
  lineare, logaritmica o mel; forma d'onda sopra; panoramica del file.
- Selezioni: tempo (T), frequenza (F), rettangolo (R), lazo (A), pennello (B); canale L, R o tutti e due.
- Schede piccole dei moduli (14 del motore, RETOUCH, le altre serie qui sotto, GAIN, PEAK LEVEL, FADE, SILENCE, FLIP POLARITY) con PREVIEW e
  RENDER; NOISE con LEARN dalla selezione. Senza selezione lavorano su tutto il file.
- La differenza fra elaborato e originale passa da una STFT e resta solo dentro la forma: fuori l'audio e' identico.
- ASSISTANT: ascolta, costruisce la catena, la mostra (LISTEN) o la applica subito (CLEAN IT, oppure da solo
  all'apertura del file). Cronologia con annulla, ripeti e salto a un passo.

### Seconda serie (`engine/src/EditMore.cpp`, 1.2.0): solo in differita, nell'app e nello SPECTRUM dentro la DAW

| modulo | cosa fa | misurato |
|---|---|---|
| VOICE ONLY | HTDemucs v4 "vocals" (Meta, MIT, lo stesso file di PRECISION): Voice e Background separati, da spento a +12 dB | voce e musica alla pari: +14 dB voce/errore; 14 s in 6 s; a 0/0 dB il file e' identico |
| ROOM TONE | rumore di stanza rifatto da spettro e larghezza stereo (LEARN, o i momenti piu' silenziosi vicini); FILL / ADD | bande entro 1,1 dB, correlazione stereo 0,79 su 0,80 |
| SOUND MATCH | 54 bande da 1/6 d'ottava; il suono imparato vale anche per gli altri file aperti | distanza dal timbro voluto 4,1 -> 0,15 dB |
| INFILL | fino a 80 ms, modello AR sui due lati e minimi quadrati | 5 ms di voce: errore -15 dB |
| DELIVERY LEVEL | LUFS integrati (BS.1770, gate) e tetto in true peak 4x | seno a 997 Hz: -3,01 LUFS |
| L/R ALIGN | ritardo (frazioni di campione) e dislivello L/R, meta' per parte | differenza fra i lati -2 -> -89 dB |
| WAVE BALANCE | rotazione di fase; AUTO cerca il picco piu' basso | armonici in fase: picco -4,9 dB |

### Terza serie (`engine/src/EditThird.cpp`, 1.3.0): solo in differita, nell'app e nello SPECTRUM dentro la DAW

| modulo | cosa fa | misurato |
|---|---|---|
| RUSTLE | strofinio dei microfoni sui vestiti: la rete della voce tiene le parole, il resto scende | errore sotto la voce 6,0 -> 13,1 dB, pause -14,7 dB, voce pulita cambiata a -43 dB (strofinio sintetico) |
| BLEED | toglie da una traccia quello che ci e' rientrato da un'altra (LEAK FROM: un file aperto, o un altro RESTAURO nel progetto); ritardo con GCC-PHAT, 5 prese complesse per bin | 6 -> 21 dB; due tracce in REAPER 6,1 -> 29,2 dB, uguale a progetto riaperto |
| MID & SIDES | centro e lati per bin: si alza, si abbassa o si tiene da solo | a 0 dB identico; centro da solo 11 -> 15 dB |
| LAYERS | note, colpi e soffio su tre livelli | a zero identico; note da sole 32,7 dB sopra l'errore |
| TAPE DRIFT | curva di velocita' letta dalle note tenute; se le due meta' delle note non sono d'accordo non tocca niente | ondeggiamento 0,39 -> 0,15 %; musica vera 0,52 -> 0,15 %; sui mix fitti spesso si ferma e lo dice |
| LOST HIGHS | trova il taglio (telefono, videochiamata, MP3) e rifa' gli acuti sopra | taglio trovato entro il 3 %, livello da -0,4 a -3,6 dB dal vero |
| STRETCH & TUNE | durata e altezza separate; VOICE tiene fermo il timbro. Nella DAW la durata resta al 100 % | altezza entro 1 cent, durata esatta |

`findCutoff`: 9 AAC veri a 24, 48 e 64 kbps e 6 file a banda di telefono e VoIP trovati tutti; zero tagli a 128 kbps e su 22 registrazioni
intere. Serve che sopra il taglio non risalga niente: in Live una voce a note tenute (armoniche finite a 4,5 kHz, aria
fino a 20) veniva presa per tagliata.

### Quarta serie (`engine/src/EditFourth.cpp`, 1.4.0): solo in differita, nell'app e nello SPECTRUM dentro la DAW

| modulo | cosa fa | misurato |
|---|---|---|
| FEEDBACK | trova i fischi sottili che crescono e restano (inneschi) e toglie solo quelli; una nota cala quasi sempre o ha armonici interi | 3 inneschi su 3, -30 dB, errore 3,2 -> 28,8 dB. Su 27 tracce vere (un minuto l'una): voci e master intatti, in 5 basi qualche nota presa per fischio (da -31 a -54 dB). Dentro una selezione basta una riga ferma |
| DROPOUTS | trova i buchi e li riempie dai due lati | 24 su 24; fino a 8 ms errore 5 dB sotto la voce, da 12 a 40 ms torna solo il livello. Nelle voci montate riempie anche i silenzi di montaggio sotto 60 ms (da 1 a 4 al minuto) |
| GUITAR NOISE | striscio sulle corde, tic del plettro, ronzio e soffio dell'amplificatore | striscio -14,7 dB, plettro -6,7, amplificatore -11,6; chitarra pulita intatta |
| INTONATION | ridisegna la melodia di una frase: inizio, meta', fine, EXPRESSION | entro 0,05 semitoni |
| MIC ALIGN | mette una traccia a tempo e in fase con un'altra, anche se i registratori si allontanano | 43 dB; 24 dB con 80 ppm di deriva; tracce che non c'entrano rifiutate |
| EQ, CHANNELS, TONES & BLEEP | EQ a fase lineare; larghezza, scambio, un lato, M/S; bip, rumore rosa, sweep | EQ entro 0,25 dB |
| FIND ALIKE | da un esempio seleziona tutti i suoni uguali | 6 su 9 in mezzo alla voce, nessun falso |

Difetti sintetici messi su voci e musiche vere: inneschi, buchi e strisci veri sono ancora da provare.

### Finestra, nomi, catene e testo (1.4.0)

La finestra non deve somigliare a RX (richiesta dell'utente): attrezzi e cronologia a **sinistra**, elenco con icone e nomi nostri.
I nomi che si conoscono da altri programmi restano in `alias` (`modules.js`) e servono solo alla ricerca. Gli id non sono cambiati.

- **Tendina che spiega** (`help.js`): si apre passando il mouse, in inglese o in italiano (tasto EN/IT, scelta comune con i plugin).
  Un comando nuovo vuole la sua riga li': `data-h` punta alla spiegazione.
- **CHAINS** (`chains.js`): 14 catene pronte e le proprie, salvate in `chains.json` nella cartella comune (le vedono app e plugin).
  + sulle schede, FROM HISTORY, trascinare per cambiare ordine, clic su un passo per regolarlo; ogni passo resta in HISTORY.
  I passi che non si possono fare si saltano e si dicono. MANY FILES (solo app): stessa catena su tanti file, un WAV nuovo accanto a ognuno.
- **A parole** (`words.js`): nell'ASSISTANT si scrive cosa non va, in italiano o in inglese. Un vocabolario locale (niente rete) capisce
  difetti, negazioni, quantita', tempi, semitoni, LUFS ed errori di battitura; i valori li misura l'assistente sull'audio. Si vede la
  catena prima di farla, con quello che ha sentito in piu' e quello che non ha capito.

Non sono plugin staccati perche' hanno bisogno di vedere tutto il pezzo (la rete lavora su 7,8 s alla volta). Il calcolo non
blocca il documento: si puo' guardare, ascoltare e fermare (STOP). La rete (84 MB) sta una volta sola: nell'app e, per i plugin,
in `~/Library/Application Support/FCP RESTAURO` (la mette `make install-plugins`) o dentro l'app in Applicazioni (la mette l'installer). Altrove si
usa quella di FCP PRECISION. `RESTAURO_DEMUCS_MODEL` per indicarla a mano.

    python3 tests/editor/servizio.py VOCE-E-MUSICA.wav [ALTRA-TRACCIA.wav]   ogni modulo, STOP e vista mentre la rete lavora
    make build/restaurod            servizio
    make editor-app                 editor/dist/mac-universal/FCP RESTAURO.app (universale, firma ad-hoc)
    tests/editor-selftest.sh F.wav  prova automatica dell'app con schermate in build/selftest
    ./build/restauro_test edit      prove di selezioni, RETOUCH, annulla, LEARN

## Nella DAW: lo spettro e i moduli staccati

Un solo pacchetto per formato (`FCP RESTAURO.component`, `FCP RESTAURO.vst3`) con dentro 15 plugin: **FCP RESTAURO** e i 14
moduli, **FCP RESTAURO Noise**, **Esses**, **Steady Level**... (`tools/gen-au-plist.py` scrive l'elenco nell'Info.plist dell'AU).

- **SPECTRUM** (plugin RESTAURO): CAPTURE registra la traccia mentre la DAW suona e si ferma con lei; si apre lo stesso editor
  dell'app (`editor/ui`, `plugin.js` fa da ponte). Con IN TRACK acceso il progetto suona la versione lavorata al posto
  dell'originale, al campione giusto; LIVE CHAIN torna ai moduli dal vivo. Codice in `plugin/core/Spectrum.cpp`.
  L'audio lavorato sta in `Captures/` nella cartella dati di RESTAURO (un file per versione, mai cancellati da soli), nel
  progetto ci sono solo nome e posizione: spostando il progetto su un altro computer va portata anche quella cartella.
- **Moduli staccati** (`editor/ui/mini`): finestre da 300 px con la grafica viva, in grigio quello che entra e a colori quello
  che esce. Gira solo lo stadio che serve: latenza 0 (Hum), 21 ms (riparazioni), 64 ms (spettrali), 314 ms (Steady Level, Pauses).
- `editor/ui/modules.js` e' l'elenco comune di moduli, manopole e grafiche per app, spettro nella DAW e moduli staccati.

    make plugin-test                     nucleo, CAPTURE, IN TRACK, stato, 14 moduli
    bash tests/daw/prova-moduli.sh       dal Terminale: installa, auval sui 15, 14 moduli in REAPER (VST3 e AU)
    python3 tests/daw/confronta-moduli.py   allineamento e VST3 = AU

## Preset

Unica sorgente `presets.json` (21 preset in 5 gruppi: Dialogue, Vocals, Music, Archive, Repair). `make` lancia
`tools/gen-presets.py`, che scrive `engine/include/restauro/Presets.h` e `ui/presets-data.js`.

## Cartelle

- `engine/` motore C++17 senza dipendenze (`Restauro.h`, `Params.cpp`, `Repair.cpp`, `Hum.cpp`, `Spectral.cpp`,
  `Dynamics.cpp`, `Engine.cpp`, `Fft`, `Assistant`, `Yamnet`, `Wav`)
- `plugin/` AU (API C) e VST3 (SDK di PRECISION), nucleo comune `RestauroCore`, email obbligatoria (`Account`, condivisa
  con PRECISION e Factory)
- `ui/` pannello sull'impianto di NAVATA, in ardesia, rame e verderame; prova nel browser: configurazione `restauro-ui` in
  `.claude/launch.json` (audio e assistente finti)
- `installer/` pkg Mac, setup Windows (NSIS), tar.gz Linux, link di Drive (`drive-links.json`)

## Rilascio

```
make pkg                                              # build/FCP-RESTAURO-<versione>-AppleSilicon.pkg e -Intel.pkg (con FCP Factory)
ZIG=.../zig zsh tools/cross-build.sh all              # build/win-x64 e build/linux-x64
NSIS=.../nsis zsh installer/build-xplat.sh all        # setup .exe e .tar.gz (con FCP Factory)
DRIVE_LINKS=$PWD/installer/drive-links.json python3 -I ../VIXER/FCP-FACTORY-app/scripts/pubblica-drive.py <chiave> <file>
python3 -I tools/sito-restauro.py && python3 -I tools/factory-restauro.py   # sito-2.0 e FCP Factory (si possono rilanciare)
```

## Da fare

1. Windows e Linux: compilati dal Mac (13/12/2026) con app, ascolto e MP3/FLAC (miniaudio), mai provati su computer veri. Su Mac (12/12, fino alla 1.3.0): auval superato da tutti e
   15, validatore VST3 705/705, i 14 moduli in REAPER allineati al campione e VST3 = AU. Voice Only nello SPECTRUM: in
   REAPER (VST3) la voce di prova passa da 0 a 13,4 dB sopra la musica, al posto giusto e identica a progetto riaperto;
   in Ableton Live 12 (AU) cattura e separa. Wind aperto in Ableton Live 12 e in Logic Pro (solo finestra e comandi).
   1.3.0: BLEED fra due tracce in REAPER (`tests/daw/reaper-bleed.lua`), cattura, EXPORT e LOST HIGHS
   in Live 12; cattura e LOST HIGHS (voce telefonica rifatta fino a 16 kHz) in Logic Pro.
   1.4.0 (12/12): 177 prove del motore, auval su tutti e 15, validatore 705/705, i 14 moduli coi nomi nuovi in REAPER (VST3 = AU,
   allineati), app impacchettata provata con catene, testo in italiano e inglese e MANY FILES. In Live 12 (AU): elenco, tendina,
   cattura, richiesta scritta (spazio e lettere restano nel plugin) e catena di 4 passi. In Logic Pro (AU):
   cattura, ASSISTANT con le frasi pronte, catena di 6 passi, riascolto a tempo, tendina sulla pagina LIVE, Hum staccato. Non provato:
   scrivere da tastiera nella casella dentro Logic (il plugin gira in AUHostingService e l'automazione non ci puo' scrivere). In REAPER la finestra nuova dello SPECTRUM non e' stata guardata.
   **Logic ricorda i nomi dei plugin finche' non cambia il numero `version` in AudioComponents**: con un nome nuovo va sempre alzato,
   e Logic va riavviato.
   Se c'e' gia' un REAPER aperto la copia di prova non si chiude da sola: `prova-moduli.sh` chiude la sua.
   Logic parte da campioni negativi per compensare la latenza: la posizione sconosciuta e' `kNoPos`, mai -1.
   Un modulo nuovo va aggiunto anche alla fabbrica VST3 (`DEF_CLASS2`): uno `static_assert` ferma la build se manca.
   Da fare: vento, strofinio, inneschi, buchi di radiomicrofono e strisci veri (finora solo sintetici), ascolto a orecchio, Mac Intel, sessioni lunghe.
2. Dopo le modifiche del 13/12 (build per Windows e Linux, installer) `auval` e le DAW sono da ripetere.
3. Editor: voce isolata in tempo reale con una rete leggera, CLIPPING in differita sui file sopra 0 dBFS.
