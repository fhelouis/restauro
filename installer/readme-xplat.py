#!/usr/bin/env python3
# FCP RESTAURO - README (EN) e LEGGIMI (IT) per il setup Windows e l'archivio Linux, come PRECISION/installer/readme-xplat.py.
# Ogni installer contiene README, LEGGIMI e l'installer di FCP Factory (regola dell'ecosistema FCP).
#   python3 -I installer/readme-xplat.py   ->  installer/win/*.txt (a capo di Windows) e installer/linux/*.txt
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import os

HERE = os.path.dirname(os.path.abspath(__file__))

ABOUT_EN = """FCP RESTAURO cleans damaged recordings, with an assistant that works by itself. Open a file in
the RESTAURO app and press CLEAN IT: it recognises the sound (speech, singing, music, old records),
measures the damage, tries the settings on your audio so that the voice never drops and builds the
chain. Then work on the spectrum: select a time, a frequency, a rectangle, or draw with the lasso or
the brush. You can write what is wrong in your own words, separate the voice from the music and run
ready-made chains on many files. The same editor opens inside your DAW, and 14 modules also come as
small live plug-ins. Everything runs on your computer: your audio never leaves it.
"""
ABOUT_IT = """FCP RESTAURO pulisce le registrazioni rovinate, con un assistente che fa da solo. Apri un file
nell'app RESTAURO e premi CLEAN IT: riconosce il suono (parlato, canto, musica, dischi vecchi),
misura i difetti, prova le regolazioni sul tuo audio perche' la voce non cali mai e costruisce la
catena. Poi lavori sullo spettro: selezioni un tempo, una frequenza, un rettangolo, oppure disegni
con il lazo o il pennello. Puoi scrivere a parole che cosa non va, separare la voce dalla musica e
passare le catene pronte su tanti file. Lo stesso editor si apre dentro la DAW e 14 moduli ci sono
anche come plugin piccoli dal vivo. Tutto succede nel tuo computer: l'audio non esce mai.
"""

INSTALL_EN = {
    'win': """INSTALL
Run the setup and follow the steps. It installs the RESTAURO app (with a shortcut in the Start
menu and on the desktop) and the VST3 plug-in in
C:\\Program Files\\Common Files\\VST3, the shared folder that every DAW scans
(Ableton Live, REAPER, Cubase, Studio One, FL Studio, Bitwig...). Then rescan the plug-ins.
At the end the setup offers to install FCP Factory too: the free app to download and update all
FCP software, manuals, patches and tutorials. Its installer (FCP-Factory-win-setup.exe) also stays
in C:\\Program Files\\FCP RESTAURO, next to this file, so you can install it later.
The app opens WAV, MP3 and FLAC files.
Windows version: Beta, not yet tested on a real Windows PC. The setup is not signed. If Windows says "Windows protected your PC":
click "More info" > "Run anyway".
The plug-in window uses the web component of Windows 10 and 11 (WebView2), already present on
most computers. If the window stays empty, update Windows: the audio works anyway.
To remove RESTAURO: Settings > Apps > FCP RESTAURO > Uninstall.
""",
    'linux': """INSTALL
Extract this archive (double click, or in a terminal:  tar xzf <archive>.tar.gz ), then in the
extracted folder run:  ./install.sh
It copies the RESTAURO app in ~/.local/share/fcp-restauro (it appears in your applications menu) and
the VST3 plug-in in ~/.vst3 (the folder REAPER, Bitwig, Ardour and the other DAWs scan).
The app opens WAV, MP3 and FLAC files.
Nothing is written outside your home folder. To remove it:  ./install.sh --uninstall
Linux version: Beta, not yet tested on a real Linux computer.
On Linux the plug-in shows the controls of your DAW (all parameters, automatable); the RESTAURO
window inside the DAW comes in a next version: use the app to work on the spectrum.
YOUR EMAIL ON LINUX: the plug-in has no window to type it, so it takes the email you gave to
FCP Factory (or to FCP PRECISION). Start FCP Factory once and enter your email: in the same
folder there is FCP-Factory-linux-x86_64.AppImage (right click > Properties > Permissions >
"Allow executing as program", or  chmod +x FCP-Factory-*.AppImage ). Without an email the
plug-in lets the audio pass unchanged. On some distributions libfuse2 is needed
(Ubuntu/Debian: sudo apt install libfuse2).
""",
}

INSTALL_IT = {
    'win': """INSTALLAZIONE
Avvia il setup e segui i passi. Installa l'app RESTAURO (con il collegamento nel menu Start e
sul desktop) e il plugin VST3 in
C:\\Program Files\\Common Files\\VST3, la cartella comune che tutte le DAW controllano
(Ableton Live, REAPER, Cubase, Studio One, FL Studio, Bitwig...). Poi fai ripetere la ricerca dei plugin.
Alla fine il setup propone di installare anche FCP Factory: l'app gratuita per scaricare e aggiornare
tutti i software FCP, i manuali, le patch e i tutorial. Il suo installer (FCP-Factory-win-setup.exe)
resta anche in C:\\Program Files\\FCP RESTAURO, accanto a questo file, per installarlo piu' tardi.
L'app apre file WAV, MP3 e FLAC.
Versione Windows: Beta, non ancora provata su un PC Windows vero. Il setup non e' firmato. Se Windows dice "PC protetto da Windows":
clic su "Ulteriori informazioni" > "Esegui comunque".
La finestra del plugin usa il componente web di Windows 10 e 11 (WebView2), gia' presente
sulla maggior parte dei computer. Se la finestra resta vuota, aggiorna Windows: l'audio funziona lo stesso.
Per togliere RESTAURO: Impostazioni > App > FCP RESTAURO > Disinstalla.
""",
    'linux': """INSTALLAZIONE
Estrai l'archivio (doppio clic, oppure nel terminale:  tar xzf <archivio>.tar.gz ), poi nella
cartella estratta lancia:  ./install.sh
Copia l'app RESTAURO in ~/.local/share/fcp-restauro (la trovi nel menu delle applicazioni) e il
plugin VST3 in ~/.vst3 (la cartella che REAPER, Bitwig, Ardour e le altre DAW controllano).
L'app apre file WAV, MP3 e FLAC.
Non scrive niente fuori dalla tua cartella home. Per toglierlo:  ./install.sh --uninstall
Versione Linux: Beta, non ancora provata su un computer Linux vero.
Su Linux il plugin mostra i controlli della DAW (tutti i parametri, automatizzabili); la finestra
di RESTAURO dentro la DAW arriva in una prossima versione: per lo spettro usa l'app.
LA TUA EMAIL SU LINUX: il plugin non ha una finestra per scriverla, quindi usa l'email che hai dato
a FCP Factory (o a FCP PRECISION). Avvia una volta FCP Factory e inserisci l'email: nella stessa
cartella c'e' FCP-Factory-linux-x86_64.AppImage (clic destro > Proprieta' > Permessi >
"Consenti l'esecuzione come programma", oppure  chmod +x FCP-Factory-*.AppImage ). Senza email
il plugin lascia passare l'audio senza toccarlo. Su alcune distribuzioni serve libfuse2
(Ubuntu/Debian: sudo apt install libfuse2).
""",
}

LEGAL_EN = """LICENSE
FCP RESTAURO is free and open source software, released under the GNU Affero General Public
License version 3 (AGPL-3.0-only). Full text: LICENSE.txt inside the program folder
and at https://www.gnu.org/licenses/agpl-3.0.html.
You may use it for any purpose, also for commercial releases, without time limits and without
blocked features. If you modify it and distribute it (or offer it over a network), you must
release your changes under the same license and keep the credits to Feliciano Chiriaco Plugins.
Donations are voluntary (10 €, every FCP software 30 €, to the association MID SIDE APS) and
unlock nothing: they support the development and hide the support window.
Third-party components keep their own licenses (texts inside the plug-in, Contents/Resources):
VST3 SDK by Steinberg (MIT), YAMNet sound recognition model by Google (Apache 2.0),
HTDemucs voice separation by Meta (MIT), Electron (MIT), miniaudio (MIT-0), Eigen (MPL-2.0),
WebView2 SDK by Microsoft (BSD-3, Windows only).
The software is provided "as is", without warranty of any kind.

YOUR EMAIL AND YOUR DATA
Who: Feliciano Chiriaco (Feliciano Chiriaco Plugins, felicianochiriaco.it) is responsible
for these data. Contact: felicianochiriaco[at]gmail.com
What: at the first start the software asks for your email. With it it sends: the email, a random
code of this computer (not linked to the hardware), the version and the operating system.
Nothing else: your audio never leaves your computer.
Why: to know who uses the software, to recognise supporters (donations) and to send you
news about new versions (mailing list).
Where: in a private Google spreadsheet of Feliciano Chiriaco (Google acts as provider).
Your email is never sold or given to third parties.
Mailing list: you can unsubscribe at any time with the link at the bottom of every email.
Your rights: you can ask to see, correct or delete your data by writing to the contact
above. Without internet the software works anyway and sends the email later.

(c) 2026 Feliciano Chiriaco Plugins · https://felicianochiriaco.it/software-restauro.html
"""
LEGAL_IT = """LICENZA
FCP RESTAURO e' software libero e open source, distribuito con la GNU Affero General Public
License versione 3 (AGPL-3.0-only). Testo completo: LICENSE.txt nella cartella del programma e https://www.gnu.org/licenses/agpl-3.0.html.
Puoi usarlo per qualsiasi scopo, anche per uscite commerciali, senza limiti di tempo e senza
funzioni bloccate. Se lo modifichi e lo distribuisci (o lo offri in rete), devi rilasciare le
modifiche con la stessa licenza e mantenere i crediti a Feliciano Chiriaco Plugins.
Le donazioni sono libere (10 €, tutti i software FCP 30 €, all'associazione MID SIDE APS) e non
sbloccano niente: sostengono lo sviluppo e nascondono la finestra di sostegno.
I componenti di terzi mantengono le loro licenze (testi dentro il plugin, Contents/Resources):
VST3 SDK di Steinberg (MIT), modello YAMNet di Google per il riconoscimento dei suoni (Apache 2.0),
separazione della voce HTDemucs di Meta (MIT), Electron (MIT), miniaudio (MIT-0), Eigen (MPL-2.0),
WebView2 SDK di Microsoft (BSD-3, solo Windows).
Il software e' fornito "cosi' com'e'", senza garanzie di alcun tipo.

LA TUA EMAIL E I TUOI DATI
Chi: Feliciano Chiriaco (Feliciano Chiriaco Plugins, felicianochiriaco.it) e' il titolare
di questi dati. Contatto: felicianochiriaco[at]gmail.com
Cosa: al primo avvio il software chiede la tua email. Con essa invia: l'email, un codice casuale
di questo computer (non legato all'hardware), la versione e il sistema operativo.
Nient'altro: il tuo audio non lascia mai il computer.
Perche': per sapere chi usa il software, riconoscere chi sostiene (donazioni) e mandarti
le novita' sulle nuove versioni (mailing list).
Dove: in un foglio Google privato di Feliciano Chiriaco (Google come fornitore).
La tua email non viene mai venduta ne' data a terzi.
Mailing list: puoi disiscriverti in ogni momento con il link in fondo a ogni email.
I tuoi diritti: puoi chiedere di vedere, correggere o cancellare i tuoi dati scrivendo al
contatto qui sopra. Senza internet il software funziona lo stesso e invia l'email piu' tardi.

(c) 2026 Feliciano Chiriaco Plugins · https://felicianochiriaco.it/software-restauro.html
"""

for plat in ('win', 'linux'):
    d = os.path.join(HERE, plat)
    os.makedirs(d, exist_ok=True)
    nl = '\r\n' if plat == 'win' else '\n'
    for name, title, about, inst, legal in (
            ('README - License and privacy.txt', 'FCP RESTAURO 1.4 · License and privacy', ABOUT_EN, INSTALL_EN[plat], LEGAL_EN),
            ('LEGGIMI - Licenza e privacy.txt', 'FCP RESTAURO 1.4 · Licenza e privacy', ABOUT_IT, INSTALL_IT[plat], LEGAL_IT)):
        text = title + '\n' + '=' * len(title) + '\n\n' + about + '\n' + inst + '\n' + legal
        with open(os.path.join(d, name), 'w', encoding='utf-8', newline='') as f:
            if plat == 'win': f.write('\ufeff')
            f.write(text.replace('\n', nl))
    print('ok', d)
