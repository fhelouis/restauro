FCP RESTAURO 1.4 · License and privacy
======================================

FCP RESTAURO cleans damaged recordings, with an assistant that works by itself. Open a file in
the RESTAURO app and press CLEAN IT: it recognises the sound (speech, singing, music, old records),
measures the damage, tries the settings on your audio so that the voice never drops and builds the
chain. Then work on the spectrum: select a time, a frequency, a rectangle, or draw with the lasso or
the brush. You can write what is wrong in your own words, separate the voice from the music and run
ready-made chains on many files. The same editor opens inside your DAW, and 14 modules also come as
small live plug-ins. Everything runs on your computer: your audio never leaves it.

INSTALL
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

LICENSE
FCP RESTAURO is free and open source software, released under the GNU Affero General Public
License version 3 (AGPL-3.0-only). Full text: LICENSE.txt inside the program folder
and at https://www.gnu.org/licenses/agpl-3.0.html.
You may use it for any purpose, also for commercial releases, without time limits and without
blocked features. If you modify it and distribute it (or offer it over a network), you must
release your changes under the same license and keep the credits to Feliciano Chiriaco Plugins.
Donations are voluntary (20 €, every FCP software 30 €, to the association MID SIDE APS) and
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
