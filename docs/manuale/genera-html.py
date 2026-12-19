#!/usr/bin/env python3
# FCP RESTAURO - scrive le quattro pagine (manuale e guida rapida, IT ed EN) da questi testi; poi genera-pdf.js le stampa.
#   python3 -I docs/manuale/genera-html.py
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import os
D = os.path.dirname(os.path.abspath(__file__))
V = '1.4'

def fig(name, lang, cap, cls=''):
    return f'<div class="fig {cls}"><img src="shots/restauro-{name}-{lang}.jpg"><i>{cap}</i></div>'
def table(rows, head):
    return f'<table><tr><th>{head[0]}</th><th>{head[1]}</th></tr>' + ''.join(f'<tr><td>{a}</td><td>{b}</td></tr>' for a, b in rows) + '</table>'
def ul(items): return '<ul>' + ''.join(f'<li>{i}</li>' for i in items) + '</ul>'
def ol(items): return '<ol>' + ''.join(f'<li>{i}</li>' for i in items) + '</ol>'

# moduli: (nome, EN, IT), per gruppo come nell'elenco dell'app
GROUPS = [
 ('DAMAGE', [('Clipping', 'rebuilds the peaks cut flat by overload', 'ricostruisce i picchi tagliati dal sovraccarico'),
   ('Clicks', 'clicks and digital ticks', 'click e tic digitali'), ('Crackle', 'vinyl crackle and fine ticks', 'crepitio del vinile e tic fini'),
   ('Mouth Noise', 'lip smacks and saliva inside the words', 'schiocchi di labbra e saliva dentro le parole'),
   ('Hum', 'mains hum and its harmonics, without notches', 'ronzio di rete e armoniche, senza notch'), ('Plosives', 'P and B pops', 'scoppi di P e B'),
   ('Retouch', 'removes a selected sound and fills the hole with what is around it', 'toglie un suono selezionato e riempie il buco con quello che c’è intorno'),
   ('Infill', 'redraws up to 80 ms of broken samples', 'ridisegna fino a 80 ms di campioni rotti'),
   ('Lost Highs', 'rebuilds the highs lost in a phone call, video call or MP3', 'rifà gli acuti persi in telefonate, videochiamate, MP3'),
   ('Tape Drift', 'straightens tape or vinyl wavering in pitch, following held notes', 'raddrizza nastro o vinile che ondeggiano, seguendo le note tenute'),
   ('Dropouts', 'finds and fills the holes of radio mics, calls and worn tapes', 'trova e riempie i buchi di radiomicrofoni, chiamate, nastri consumati')]),
 ('NOISE &amp; ROOM', [('Noise', 'hiss and background noise; adaptive, or LEARN from a piece with noise only', 'fruscio e rumore di fondo; adattivo, o LEARN da un pezzo di solo rumore'),
   ('Less Room', 'takes the room off the sound', 'toglie la stanza'), ('Wind', 'wind and air rumble on the microphone', 'vento e colpi d’aria sul microfono'),
   ('Rustle', 'clothes brushing a lapel microphone', 'vestiti che strofinano il microfonino'), ('Bleed', 'removes what another track leaked into this one', 'toglie quello che è rientrato da un’altra traccia'),
   ('Feedback', 'thin howling whistles only', 'solo i fischi sottili da innesco'), ('Guitar Noise', 'string squeaks, pick ticks, amplifier buzz and hiss', 'striscio sulle corde, plettro, ronzio dell’amplificatore'),
   ('Room Tone', 'fills holes with the room tone of the recording', 'riempie i buchi col rumore di stanza della ripresa'),
   ('Breaths', 'breaths between phrases', 'respiri fra le frasi'), ('Esses', 'spectral de-esser: only the sibilance', 'de-esser spettrale: solo la sibilante')]),
 ('VOICE', [('Voice Only', 'a neural network separates the voice from everything else', 'una rete neurale separa la voce da tutto il resto'),
   ('Intonation', 'redraws the melody of a spoken phrase: start, middle, end', 'ridisegna la melodia di una frase parlata: inizio, metà, fine'),
   ('Tone', 'brings back body and air, tames boom and rumble', 'ridà corpo e aria, doma rimbombo e rombo'),
   ('Steady Level', 'keeps the voice at one volume without raising the pauses', 'tiene la voce a un volume senza alzare le pause'), ('Pauses', 'lowers the room between phrases', 'abbassa la stanza fra le frasi')]),
 ('SPLIT &amp; SHAPE', [('Mid &amp; Sides', 'centre and sides of a stereo mix', 'centro e lati di un mix stereo'), ('Layers', 'separate volumes for notes, noise and hits', 'volumi separati per note, soffio e colpi'),
   ('Stretch &amp; Tune', 'length and pitch, one without the other', 'durata e intonazione, l’una senza l’altra')]),
 ('MATCH &amp; LEVEL', [('EQ', 'linear phase equaliser', 'equalizzatore a fase lineare'), ('Sound Match', 'LEARN a piece that sounds right, make another sound like it', 'LEARN di un pezzo che suona bene, e il resto gli somiglia'),
   ('Delivery Level', 'delivery loudness (LUFS) with a peak ceiling', 'volume di consegna (LUFS) con tetto sui picchi'), ('Mic Align', 'puts a track in time and phase with another', 'mette una traccia a tempo e in fase con un’altra'),
   ('L/R Align', 'lines up left and right', 'allinea sinistra e destra'), ('Wave Balance', 'turns the phase for a more symmetrical wave and more headroom', 'ruota la fase: onda più simmetrica, più margine')]),
 ('TOOLS', [('Gain · Peak Level', 'volume and normalisation', 'volume e normalizzazione'), ('Fade In · Fade Out · Silence', 'fades and silence', 'dissolvenze e silenzio'),
   ('Flip Polarity · Channels', 'polarity, stereo width, swapped or single side', 'polarità, ampiezza stereo, lati scambiati o singoli'),
   ('Tones &amp; Bleep', 'bleep over a word, pink noise, sweep', 'bip sopra una parola, rumore rosa, sweep'),
   ('Find Alike', 'select one cough or beep and every similar sound gets selected', 'seleziona un colpo di tosse o un bip e si selezionano tutti quelli uguali')]),
]
def modules(k, head): return ''.join(f'<h3>{g}</h3>' + table([(m[0], m[k]) for m in l], head) for g, l in GROUPS)
MACPKG = ('<code>FCP-RESTAURO-1.4.3-AppleSilicon.pkg</code>', '<code>FCP-RESTAURO-1.4.3-Intel.pkg</code>')
WIN, LIN = '<code>FCP-RESTAURO-1.4.3-Windows-x64-setup.exe</code>', '<code>FCP-RESTAURO-1.4.3-Linux-x64.tar.gz</code>'

IT = dict(
 lang='it', title='Manuale', sub='Restauro audio con un assistente · app, editor dentro la DAW e moduli AU / VST3',
 blurb='Un assistente ascolta e costruisce la catena · lo spettro, e ci lavori sopra · 14 moduli dal vivo · tutto nel tuo computer',
 badge='VERSIONE 1.4 · MANUALE', toc='Indice',
 foot='macOS 11 o successivo (Apple Silicon e Intel): app, Audio Unit e VST3 · Windows 10 / 11 a 64 bit e Linux 64 bit: app e VST3 (Beta)',
 sections=[
 ('Che cos’è RESTAURO', '<p>FCP RESTAURO pulisce le registrazioni rovinate: fruscio, ronzio, click, schiocchi di bocca, picchi tagliati, stanza, vento, respiri, esse dure. Ha tre forme che lavorano insieme:</p>'
   + ul(['<b>l’app</b>, per lavorare sui file guardando lo spettro;', '<b>lo stesso editor dentro la DAW</b> (pagina SPECTRUM del plugin), sulla traccia catturata;', '<b>i moduli dal vivo</b>: il plugin RESTAURO con la sua catena e 14 plugin piccoli, uno per difetto.'])
   + '<p>Tutto avviene nel tuo computer: l’audio non viene mai inviato da nessuna parte.</p>' + fig('window', 'it', 'L’app: attrezzi e cronologia a sinistra, spettro al centro, la scheda del modulo sopra.')),
 ('Installazione', f'<h3>macOS (11 Big Sur o successivo)</h3><p>Due installer: {MACPKG[0]} per i Mac M1, M2, M3, M4 e {MACPKG[1]} per i Mac Intel (menu Apple › Informazioni su questo Mac).</p>'
   + table([('App FCP RESTAURO', 'Applicazioni'), ('Audio Unit', '/Library/Audio/Plug-Ins/Components'), ('VST3', '/Library/Audio/Plug-Ins/VST3'), ('FCP Factory', 'Applicazioni')], ('Cosa', 'Dove')) +
   '<p>Il pacchetto non è firmato con un certificato Apple: se macOS lo blocca, <b>clic destro › Apri</b> (oppure Impostazioni di Sistema › Privacy e sicurezza › Apri comunque). Poi fai ripetere alla DAW la ricerca dei plugin.</p>'
   f'<h3>Windows 10 / 11 (Beta)</h3><p>{WIN} installa l’app (collegamento nel menu Start e sul desktop), il VST3 in <code>C:\\Program Files\\Common Files\\VST3</code> e propone FCP Factory. Il setup non è firmato: «Ulteriori informazioni» › «Esegui comunque». La finestra del plugin usa il componente web WebView2.</p>'
   f'<h3>Linux (Beta)</h3><p>Estrai {LIN} e lancia <code>./install.sh</code>: l’app va in <code>~/.local/share/fcp-restauro</code> (e nel menu delle applicazioni), il VST3 in <code>~/.vst3</code>. Su Linux il plugin <b>non ha una finestra sua</b>: mostra i controlli della DAW, quindi niente pagina SPECTRUM nella DAW; per lo spettro usa l’app. L’email il plugin la prende da FCP Factory o FCP PRECISION.</p>'
   '<div class="note">Le versioni Windows e Linux sono <b>Beta</b>: compilate da un Mac e <b>mai provate su un computer Windows o Linux vero</b>. Ogni segnalazione aiuta.</div>'),
 ('Primo avvio: email', '<p>Come tutti i software FCP, RESTAURO chiede un’<b>email</b> la prima volta. Se l’hai già data a FCP Factory o a PRECISION sullo stesso computer la riprende da sé. Senza email l’audio non viene elaborato (il plugin lo lascia passare com’è). Il software è gratuito e completo; le donazioni sono libere.</p>'),
 ('Cominciare con l’app', ol(['Apri un file con <b>OPEN</b> o trascinalo nella finestra. Ogni file è una scheda.', 'Premi <b>ASSISTANT</b>: <b>CLEAN IT</b> pulisce subito, <b>LISTEN</b> ti mostra prima la catena.', 'Per un difetto solo: selezionalo sullo spettro, apri l’attrezzo dall’elenco a sinistra, <b>PREVIEW</b> per sentire, <b>RENDER</b> per applicare.', 'Ogni passo resta in <b>HISTORY</b>: si annulla, si ripete, si torna indietro.', '<b>EXPORT</b> salva un file nuovo: l’originale non si tocca.'])
   + '<p>Sul Mac l’app apre WAV, AIFF, MP3, M4A/AAC, FLAC e CAF; su Windows e Linux WAV, MP3 e FLAC.</p><div class="tip">Con la casella <b>Clean automatically when a file opens</b> l’assistente pulisce da solo ogni file che apri.</div>'),
 ('L’assistente', '<p>Riconosce che cosa suona (parlato, canto, musica, dischi vecchi), misura i difetti, prova le regolazioni sul tuo audio e tiene la pulizia più forte che non abbassa il corpo della voce. Puoi <b>scrivergli</b> che cosa non va, in italiano o in inglese: «c’è un ronzio e troppa stanza, non toccare i respiri». Capisce difetti, negazioni, quantità, tempi, semitoni e LUFS, con un vocabolario locale (niente rete), e ti dice quello che non ha capito.</p>'
   + fig('assistant', 'it', 'ASSISTANT: la richiesta a parole e la catena proposta.') + table([('WHAT IS IT', 'che cos’è l’audio; AUTO lo riconosce'), ('STRENGTH', 'GENTLE, NORMAL o STRONG'), ('LISTEN', 'ascolta e mostra la catena senza toccare il file'), ('CLEAN IT', 'pulisce'), ('OPEN IN CHAINS', 'porta la catena in CHAINS per ritoccarla o salvarla')], ('Comando', 'Cosa fa'))),
 ('Lo spettro e le selezioni', '<p>Il colore più chiaro è sempre il suono più forte. <b>DARK</b> e <b>LIGHT</b> (o AUTO, o trascinando la barra dei colori) regolano il contrasto; tre mappe: PATINA, EMBER, GREY; scala lineare, logaritmica o mel; <b>WAVE</b> mostra la forma d’onda sopra.</p>'
   + table([('T · F · R', 'tratto di tempo · banda di frequenze · rettangolo'), ('A · B', 'lazo · pennello (con Shift si aggiunge)'), ('L+R · L · R', 'canale su cui lavorare')], ('Selezione', 'Che cosa'))
   + '<p>Il modulo agisce <b>solo dentro la selezione</b>: fuori il suono resta identico. Senza selezione lavora su tutto il file.</p><p><b>Più file</b>: <span class="k">C</span> ne mette due uno sotto l’altro, <span class="k">X</span> passa dall’uno all’altro continuando a suonare dallo stesso punto.</p>'),
 ('Gli attrezzi', '<p>Si scelgono dall’elenco a sinistra (la casella di ricerca capisce anche il difetto: «fruscio», «eco»). Passando il mouse su ogni comando compare la spiegazione, in inglese o in italiano (tasto EN/IT).</p>' + modules(2, ('Attrezzo', 'Cosa fa'))
   + '<div class="note">Wind, Rustle, Feedback, Dropouts e Guitar Noise sono i più giovani: misurati soprattutto su difetti ricostruiti. Feedback su alcune basi scambia una nota per un fischio: controlla con PREVIEW, o lavora dentro una selezione. Dropouts può riempire anche i silenzi di montaggio molto corti.</div>'),
 ('CHAINS: le catene', '<p>Una catena è una fila di attrezzi eseguiti uno dopo l’altro. Ce ne sono <b>14 pronte</b> (podcast, telefonata, intervista, vinile, nastro, audiolibro…) e salvi le tue: col <b>+</b> sulle schede, da <b>FROM HISTORY</b>, trascinando per cambiare l’ordine. <b>MANY FILES</b> (solo app) passa la stessa catena su tanti file e scrive un WAV nuovo accanto a ognuno.</p>' + fig('chains', 'it', 'Una catena pronta caricata, con i suoi passi.')),
 ('Dentro la DAW: SPECTRUM', ol(['Metti <b>FCP RESTAURO</b> sulla traccia, come primo effetto, e apri la pagina <b>SPECTRUM</b>.', 'Premi <b>CAPTURE</b> e fai suonare la DAW; quando si ferma compare lo spettro. Il righello e l’orologio seguono la DAW: battute e movimenti del progetto quando la DAW dà tempo e metro, altrimenti il tempo del progetto in minuti e secondi.', 'Pulisci come nell’app.', 'Con <b>IN TRACK</b> acceso il progetto suona la versione lavorata al posto dell’originale, al campione giusto. <b>LIVE CHAIN</b> torna ai moduli dal vivo.'])
   + fig('daw', 'it', 'Lo spettro dentro la DAW.') + '<div class="note">L’audio lavorato sta nella cartella <code>Captures</code> dei dati di RESTAURO; nel progetto ci sono solo nome e posizione. Spostando il progetto su un altro computer <b>porta anche quella cartella</b>. Se cambi la frequenza di campionamento, cattura di nuovo.</div>'),
 ('I moduli dal vivo', '<p>Il plugin <b>FCP RESTAURO</b> ha la catena completa dal vivo: <b>LISTEN</b> (mentre la traccia suona, fino a 20 s), poi <b>APPLY</b>; 21 preset; MIX, OUTPUT, <b>DELTA</b> (senti solo quello che si toglie). Latenza <b>335 ms</b>, compensata dalla DAW: serve per pulire e mixare, non per ascoltarsi mentre si registra.</p>'
   '<p>I <b>14 plugin piccoli</b> (Clipping, Clicks, Crackle, Mouth Noise, Hum, Plosives, Noise, Less Room, Wind, Breaths, Esses, Tone, Steady Level, Pauses) fanno girare un solo stadio: latenza da 0 (Hum) a 21 ms (riparazioni), 64 ms (spettrali), 314 ms (Steady Level, Pauses). In grigio quello che entra, a colori quello che esce.</p>' + fig('modules', 'it', 'Otto dei moduli piccoli.')),
 ('Scorciatoie', table([('Spazio · L', 'ascolta e ferma · ripete'), ('T F R A B', 'strumenti di selezione'), ('Z · 0 · + −', 'zoom sulla selezione · tutto · avvicina e allontana'), ('C · X', 'confronta due file · passa dall’uno all’altro'), ('Canc', 'silenzia un tratto selezionato nel tempo'), ('Esc', 'chiude la finestra aperta o toglie la selezione'), ('Cmd + Z (con Shift)', 'annulla, ripeti'), ('Cmd + O · Cmd + N', 'apri · nuova finestra (app)')], ('Tasti', 'Effetto'))
   + '<p>Su Windows e Linux <span class="k">Ctrl</span> al posto di <span class="k">Cmd</span>.</p>'),
 ('Se qualcosa non va', table([('L’audio non cambia', 'controlla di aver dato l’email e che Active sia acceso'), ('«Learn the noise first»', 'seleziona un pezzo di solo rumore e premi LEARN'), ('La voce sembra assottigliata', 'STRENGTH su GENTLE, o togli un passo dalla catena; ascolta con DELTA'), ('IN TRACK è spento', 'cattura la traccia mentre la DAW suona'), ('Voice Only è lento', 'è una rete neurale: su computer lenti richiede tempo; STOP la ferma'), ('La finestra del plugin è vuota (Windows)', 'aggiorna Windows (WebView2)')], ('Problema', 'Cosa fare'))),
 ('Licenza, privacy e crediti', '<p>Software libero con licenza <b>GNU AGPL-3.0-only</b>. L’email viene registrata da Feliciano Chiriaco Plugins con un codice casuale del computer, la versione e il sistema, e aggiunta alla mailing list FCP (ci si disiscrive con il link in ogni email). L’audio non lascia mai il computer. VST3 SDK © Steinberg (MIT), Electron (MIT), YAMNet © Google (Apache 2.0), HTDemucs © Meta (MIT), WebView2 © Microsoft; su Windows e Linux anche Eigen (MPL-2.0) e miniaudio. RESTAURO è un progetto originale, non affiliato ad altri produttori.</p>'),
 ],
 qsub='Guida rapida · app, AU e VST3', qsteps='In cinque passi', qgood='Da sapere', qfull='Manuale completo', qfile='FCP-RESTAURO_Manuale.pdf',
 steps=['Apri un file (<b>OPEN</b> o trascina); la prima volta dai la tua email.', '<b>ASSISTANT</b> › <b>CLEAN IT</b> (o <b>LISTEN</b> per vedere prima la catena).', 'Per un difetto: <b>selezionalo</b> sullo spettro, scegli l’attrezzo, <b>PREVIEW</b>, <b>RENDER</b>.', '<b>EXPORT</b> per salvare il file pulito.', 'Nella DAW: <b>SPECTRUM</b> › <b>CAPTURE</b> › play › pulisci › <b>IN TRACK</b>.'],
 good=['Il plugin dal vivo ha 335 ms di latenza, compensata dalla DAW: non usarlo per monitorare mentre registri.', 'Spostando il progetto porta anche la cartella Captures.', 'DELTA fa sentire solo quello che viene tolto.', 'Windows e Linux sono Beta, mai provate su computer veri; su Linux il plugin non ha la finestra.'],
)
EN = dict(
 lang='en', title='Manual', sub='Audio restoration with an assistant · app, editor inside the DAW and AU / VST3 modules',
 blurb='An assistant listens and builds the chain · a spectrum you work on · 14 live modules · everything on your computer',
 badge='VERSION 1.4 · USER MANUAL', toc='Contents',
 foot='macOS 11 or later (Apple Silicon and Intel): app, Audio Unit and VST3 · Windows 10 / 11 64-bit and Linux 64-bit: app and VST3 (Beta)',
 sections=[
 ('What RESTAURO is', '<p>FCP RESTAURO cleans damaged recordings: hiss, hum, clicks, mouth noise, clipped peaks, room, wind, breaths, harsh esses. It comes in three forms that work together:</p>'
   + ul(['<b>the app</b>, to work on files while looking at the spectrum;', '<b>the same editor inside your DAW</b> (SPECTRUM page of the plug-in), on the captured track;', '<b>the live modules</b>: the RESTAURO plug-in with its chain and 14 small plug-ins, one for each kind of damage.'])
   + '<p>Everything happens on your computer: audio is never sent anywhere.</p>' + fig('window', 'en', 'The app: tools and history on the left, the spectrum in the middle, the module card on top.')),
 ('Installation', f'<h3>macOS (11 Big Sur or later)</h3><p>Two installers: {MACPKG[0]} for M1, M2, M3, M4 Macs and {MACPKG[1]} for Intel Macs (Apple menu › About This Mac).</p>'
   + table([('FCP RESTAURO app', 'Applications'), ('Audio Unit', '/Library/Audio/Plug-Ins/Components'), ('VST3', '/Library/Audio/Plug-Ins/VST3'), ('FCP Factory', 'Applications')], ('What', 'Where')) +
   '<p>The package is not signed with an Apple certificate: if macOS blocks it, <b>right-click › Open</b> (or System Settings › Privacy &amp; Security › Open Anyway). Then rescan the plug-ins in your DAW.</p>'
   f'<h3>Windows 10 / 11 (Beta)</h3><p>{WIN} installs the app (shortcuts in the Start menu and on the desktop), the VST3 in <code>C:\\Program Files\\Common Files\\VST3</code> and offers FCP Factory. The setup is not signed: “More info” › “Run anyway”. The plug-in window uses the WebView2 web component.</p>'
   f'<h3>Linux (Beta)</h3><p>Extract {LIN} and run <code>./install.sh</code>: the app goes to <code>~/.local/share/fcp-restauro</code> (and your applications menu), the VST3 to <code>~/.vst3</code>. On Linux the plug-in <b>has no window of its own</b>: it shows the DAW controls, so there is no SPECTRUM page in the DAW; use the app for the spectrum. The plug-in takes your email from FCP Factory or FCP PRECISION.</p>'
   '<div class="note">The Windows and Linux versions are <b>Beta</b>: built on a Mac and <b>never tested on a real Windows or Linux computer</b>. Every report helps.</div>'),
 ('First start: email', '<p>Like all FCP software, RESTAURO asks for an <b>email</b> the first time. If you already gave it to FCP Factory or PRECISION on the same computer, it picks it up by itself. Without an email no processing happens (the plug-in passes audio unchanged). The software is free and complete; donations are voluntary.</p>'),
 ('Getting started with the app', ol(['Open a file with <b>OPEN</b> or drop it on the window. Every file is a tab.', 'Press <b>ASSISTANT</b>: <b>CLEAN IT</b> cleans right away, <b>LISTEN</b> shows you the chain first.', 'For a single problem: select it on the spectrum, open the tool from the list on the left, <b>PREVIEW</b> to hear it, <b>RENDER</b> to apply it.', 'Every step stays in <b>HISTORY</b>: undo, redo, jump back.', '<b>EXPORT</b> saves a new file: the original is never touched.'])
   + '<p>On the Mac the app opens WAV, AIFF, MP3, M4A/AAC, FLAC and CAF; on Windows and Linux WAV, MP3 and FLAC.</p><div class="tip">With <b>Clean automatically when a file opens</b> the assistant cleans every file you open.</div>'),
 ('The assistant', '<p>It recognises what is playing (speech, singing, music, old records), measures the damage, tries the settings on your audio and keeps the strongest cleaning that does not lower the body of the voice. You can <b>write</b> what is wrong, in English or Italian: “there is a hum and too much room, do not touch the breaths”. It understands problems, negations, amounts, times, semitones and LUFS with a local vocabulary (no network), and tells you what it did not understand.</p>'
   + fig('assistant', 'en', 'ASSISTANT: your request in words and the chain it proposes.') + table([('WHAT IS IT', 'what the audio is; AUTO recognises it'), ('STRENGTH', 'GENTLE, NORMAL or STRONG'), ('LISTEN', 'listens and shows the chain without touching the file'), ('CLEAN IT', 'cleans'), ('OPEN IN CHAINS', 'takes the chain to CHAINS to adjust or save it')], ('Control', 'What it does'))),
 ('Spectrum and selections', '<p>Lighter always means louder. <b>DARK</b> and <b>LIGHT</b> (or AUTO, or dragging the colour bar) set the contrast; three maps: PATINA, EMBER, GREY; linear, logarithmic or mel scale; <b>WAVE</b> overlays the waveform.</p>'
   + table([('T · F · R', 'stretch of time · frequency band · rectangle'), ('A · B', 'lasso · brush (Shift adds)'), ('L+R · L · R', 'channel to work on')], ('Selection', 'What'))
   + '<p>A module works <b>only inside the selection</b>: outside it the sound stays identical. With no selection it works on the whole file.</p><p><b>Several files</b>: <span class="k">C</span> stacks two, <span class="k">X</span> switches between them while playing from the same point.</p>'),
 ('The tools', '<p>Choose them from the list on the left (the search box also understands the problem: “hiss”, “echo”). Hovering any control shows an explanation, in English or Italian (EN/IT button).</p>' + modules(1, ('Tool', 'What it does'))
   + '<div class="note">Wind, Rustle, Feedback, Dropouts and Guitar Noise are the youngest: measured mostly on recreated damage. On some backing tracks Feedback takes a note for a whistle: check with PREVIEW, or work inside a selection. Dropouts may also fill very short editing silences.</div>'),
 ('CHAINS', '<p>A chain is a row of tools run one after the other. <b>14 are ready-made</b> (podcast, phone call, interview, vinyl, tape, audiobook…) and you can save your own: with <b>+</b> on the cards, <b>FROM HISTORY</b>, dragging to reorder. <b>MANY FILES</b> (app only) runs the same chain on many files and writes a new WAV next to each.</p>' + fig('chains', 'en', 'A ready-made chain and its steps.')),
 ('Inside the DAW: SPECTRUM', ol(['Put <b>FCP RESTAURO</b> first on the track and open the <b>SPECTRUM</b> page.', 'Press <b>CAPTURE</b> and play in the DAW; when it stops the spectrum appears. The ruler and the clock follow the DAW: the project’s bars and beats when the DAW gives tempo and metre, otherwise the project time in minutes and seconds.', 'Clean as in the app.', 'With <b>IN TRACK</b> on, the project plays the processed version in place of the original, sample-accurate. <b>LIVE CHAIN</b> goes back to the live modules.'])
   + fig('daw', 'en', 'The spectrum inside the DAW.') + '<div class="note">The processed audio is in the <code>Captures</code> folder of the RESTAURO data; the project keeps only name and position. When you move a project to another computer <b>take that folder too</b>. If you change the sample rate, capture again.</div>'),
 ('Live modules', '<p>The <b>FCP RESTAURO</b> plug-in runs the whole chain live: <b>LISTEN</b> (while the track plays, up to 20 s), then <b>APPLY</b>; 21 presets; MIX, OUTPUT, <b>DELTA</b> (hear only what is removed). Latency <b>335 ms</b>, compensated by the DAW: use it to clean and mix, not to monitor while recording.</p>'
   '<p>The <b>14 small plug-ins</b> (Clipping, Clicks, Crackle, Mouth Noise, Hum, Plosives, Noise, Less Room, Wind, Breaths, Esses, Tone, Steady Level, Pauses) run a single stage: latency from 0 (Hum) to 21 ms (repairs), 64 ms (spectral), 314 ms (Steady Level, Pauses). What goes in is grey, what comes out is in colour.</p>' + fig('modules', 'en', 'Eight of the small modules.')),
 ('Shortcuts', table([('Space · L', 'play and stop · loop'), ('T F R A B', 'selection tools'), ('Z · 0 · + −', 'zoom to selection · all · in and out'), ('C · X', 'compare two files · switch between them'), ('Delete', 'silences a time selection'), ('Esc', 'closes the open window or clears the selection'), ('Cmd + Z (with Shift)', 'undo, redo'), ('Cmd + O · Cmd + N', 'open · new window (app)')], ('Keys', 'Effect'))
   + '<p>On Windows and Linux <span class="k">Ctrl</span> replaces <span class="k">Cmd</span>.</p>'),
 ('If something goes wrong', table([('Audio does not change', 'check that you gave your email and that Active is on'), ('“Learn the noise first”', 'select a piece with only noise and press LEARN'), ('The voice sounds thinner', 'STRENGTH on GENTLE, or remove a step from the chain; listen with DELTA'), ('IN TRACK is greyed out', 'capture the track while the DAW plays'), ('Voice Only is slow', 'it is a neural network: slow computers take a while; STOP cancels'), ('Empty plug-in window (Windows)', 'update Windows (WebView2)')], ('Problem', 'What to do'))),
 ('Licence, privacy and credits', '<p>Free software under the <b>GNU AGPL-3.0-only</b> licence. Your email is registered by Feliciano Chiriaco Plugins with a random computer code, version and system, and added to the FCP mailing list (unsubscribe with the link in every email). Audio never leaves your computer. VST3 SDK © Steinberg (MIT), Electron (MIT), YAMNet © Google (Apache 2.0), HTDemucs © Meta (MIT), WebView2 © Microsoft; on Windows and Linux also Eigen (MPL-2.0) and miniaudio. RESTAURO is an original project, not affiliated with any other manufacturer.</p>'),
 ],
 qsub='Quick guide · app, AU and VST3', qsteps='In five steps', qgood='Good to know', qfull='Full manual', qfile='FCP-RESTAURO_Manual.pdf',
 steps=['Open a file (<b>OPEN</b> or drop it); the first time give your email.', '<b>ASSISTANT</b> › <b>CLEAN IT</b> (or <b>LISTEN</b> to see the chain first).', 'For one problem: <b>select it</b> on the spectrum, pick the tool, <b>PREVIEW</b>, <b>RENDER</b>.', '<b>EXPORT</b> to save the clean file.', 'In the DAW: <b>SPECTRUM</b> › <b>CAPTURE</b> › play › clean › <b>IN TRACK</b>.'],
 good=['The live plug-in has 335 ms latency, compensated by the DAW: do not monitor through it while recording.', 'When moving a project, take the Captures folder too.', 'DELTA plays only what is removed.', 'Windows and Linux are Beta, never tested on real computers; on Linux the plug-in has no window.'],
)

QCSS = ('.qh{display:flex;align-items:center;gap:16px;background:var(--ink);color:var(--cream);padding:14px 18px;border-radius:10px}.qh .logo{width:70mm;height:auto}.qh div{font:600 10.5pt Inter;color:#E8A06E}'
        'h2{font-size:13pt;margin:12px 0 4px}.fig img{max-width:68%}')

for t, man, quick in ((IT, 'manuale-it.html', 'guida-rapida-it.html'), (EN, 'manual-en.html', 'quick-guide-en.html')):
    toc = ''.join(f'<li>{i}. {n}</li>' for i, (n, _) in enumerate(t['sections'], 1))
    body = ''.join(f'<h2>{i}. {n}</h2>{c}' for i, (n, c) in enumerate(t['sections'], 1))
    head = f'<!doctype html><html lang="{t["lang"]}"><meta charset="utf-8">'
    open(os.path.join(D, man), 'w', encoding='utf-8').write(
        f'{head}<title>FCP RESTAURO {V} · {t["title"]}</title><style>/*CSS*/</style><body><section class="cover"><!--LOGO--><div class="t">{t["sub"]}</div><div class="s">{t["blurb"]}</div>'
        f'<span class="v">{t["badge"]}</span><div class="f">© 2026 Feliciano Chiriaco Plugins · felicianochiriaco.it · GNU AGPL-3.0-only<br>{t["foot"]}</div></section>'
        f'<h2>{t["toc"]}</h2><ul class="toc">{toc}</ul>{body}</body></html>')
    open(os.path.join(D, quick), 'w', encoding='utf-8').write(
        f'{head}<title>FCP RESTAURO {V}</title><style>/*CSS*/{QCSS}</style><body><div class="qh"><!--LOGO--><div>{t["qsub"]}</div></div>{fig("window", t["lang"], "")}'
        f'<h2>{t["qsteps"]}</h2>{ol(t["steps"])}<h2>{t["qgood"]}</h2>{ul(t["good"])}<p class="mu">{t["qfull"]}: felicianochiriaco.it/doc/{t["qfile"]} · felicianochiriaco.it/software-restauro.html</p>'
        f'<p class="mu">© 2026 Feliciano Chiriaco Plugins · GNU AGPL-3.0-only</p></body></html>')
    print('ok', man, quick)
