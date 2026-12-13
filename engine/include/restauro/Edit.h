// FCP RESTAURO - EDITOR: il documento audio dell'editor (come un programma di restauro da tavolo).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Un file in memoria (tutti i canali), una selezione e la cronologia. Ogni operazione lavora solo dentro la
// selezione: un tratto di tempo, una banda di frequenze, un rettangolo, oppure forme libere (lazo, pennello) sul
// sonogramma. Il modulo elabora il tratto con un po' di contesto prima e dopo (gli stimatori adattivi partono gia'
// pronti); poi la differenza fra elaborato e originale passa da una STFT e viene tenuta solo dentro la forma, con
// bordi morbidi nel tempo (10 ms) e in frequenza (un terzo d'ottava). Ogni passo resta nella cronologia (annulla,
// ripeti, torna a un passo qualsiasi) salvando solo il tratto cambiato.
//
// Moduli in differita propri dell'editor (oltre ai 13 del motore):
//   SPECTRAL REPAIR  ATTENUATE: ogni bin della selezione scende al livello che ha intorno (tosse, telefono, sedia,
//                    cigolio dentro la parola); REPLACE: modulo interpolato fra prima e dopo, fase propria;
//                    PATTERN: ricopre con l'audio che viene subito prima (ripetuto e incrociato).
//   GAIN, NORMALIZE, FADE IN/OUT, SILENCE, INVERT.
//   VOICE ISOLATE    rete neurale (HTDemucs, vedi Separate.h): volume della voce e di tutto il resto, separati
//   AMBIENCE         rumore di stanza rifatto da quello della registrazione: riempie i buchi o va sotto
//   EQ MATCH         timbro della selezione portato verso quello di un pezzo di riferimento (anche di un altro file)
//   INTERPOLATE      pochi millisecondi rotti ricostruiti dal suono ai due lati (modello autoregressivo)
//   LOUDNESS         volume integrato in LUFS (BS.1770 con gate) e tetto in true peak
//   AZIMUTH          ritardo e dislivello fra sinistro e destro (testina storta, due microfoni)
//   DE-RUSTLE        fruscio di vestiti sul microfono: la rete tiene la voce, dal resto si tolgono solo le folate
//   DE-BLEED         toglie da una traccia quello che un'altra traccia (il riferimento) ci ha fatto entrare
//   CENTER EXTRACT   da un file stereo: volume di quello che sta al centro e di tutto il resto
//   DECONSTRUCT      volume separato di note, rumore e colpi
//   WOW & FLUTTER    intonazione che ondeggia (nastro, vinile) raddrizzata seguendo le note tenute
//   SPECTRAL RECOVERY acuti tagliati (telefono, videochiamata, MP3) rifatti da quello che c'e' sotto il taglio
//   TIME & PITCH     durata e intonazione indipendenti, con la possibilita' di tenere fermo il timbro della voce
//   DE-FEEDBACK      inneschi del microfono: righe sottili e ferme che crescono, tolte fino al fondo
//   DROPOUTS         buchi netti (radiomicrofono, videochiamata, nastro) trovati e riempiti da soli
//   GUITAR DE-NOISE  striscio delle dita sulle corde, scatto del plettro, ronzio e soffio dell'amplificatore
//   PITCH CONTOUR    intonazione di una frase ridisegnata (inizio, meta', fine) o piu' o meno espressiva
//   ALIGN            mette una traccia a tempo e in fase con un'altra, anche se le due si allontanano
//   EQ, CHANNELS, SIGNAL: equalizzatore a fase lineare, canali e larghezza, tono, rumore o sweep di prova
//   PHASE            rotazione di fase: forma d'onda simmetrica, piu' margine senza toccare il timbro
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "restauro/Restauro.h"

namespace restauro {
namespace edit {

struct Selection {
    double t0 = 0, t1 = 0;          // secondi; t1 <= t0: tutto il file
    double f0 = 0, f1 = 0;          // Hz; f1 <= f0: tutte le frequenze
    // forme libere (lazo, pennello): poligoni di punti (secondi, Hz). Se ci sono, valgono loro (dentro t0..t1).
    std::vector<std::vector<std::pair<double, double>>> shapes;
    std::vector<int> channels;      // vuoto: tutti
    double fade = 0.010;            // dissolvenza dentro i bordi (s): 0 per INTERPOLATE, che toglie un pezzo rotto intero
    double stretch = 1;             // TIME & PITCH: il tratto diventa lungo (t1 - t0) * stretch (niente frequenze ne' canali)
    bool hasFreq() const { return f1 > f0 || !shapes.empty(); }
};

struct Step {
    std::string label;
    size_t s0 = 0, s1 = 0;                     // tratto cambiato [s0, s1) (before e after lunghi diversi solo con TIME)
    std::vector<std::vector<float>> before, after;
};

// Vista del sonogramma e della forma d'onda per un tratto: cols colonne, rows righe (riga 0 in basso).
struct View {
    int cols = 0, rows = 0;
    double t0 = 0, t1 = 0, fs = 48000;
    int scale = 0;                             // 0 lineare, 1 logaritmica, 2 mel (vedi rowFreq)
    double fmin = 20;
    std::vector<unsigned char> spec;           // rows x cols, colonna per colonna; 0 = -130 dB, 255 = 0 dB
    std::vector<std::vector<float>> wmin, wmax;  // per canale, per colonna
};

// Elaborazione di un tratto: riceve il blocco con il contesto (canali x campioni) e lo cambia sul posto.
// a, b: inizio e fine della selezione dentro il blocco.
using Processor = std::function<bool(std::vector<std::vector<float>>& block, double fs, size_t a, size_t b, std::string& err)>;

class Document {
public:
    bool empty() const { return ch_.empty() || ch_[0].empty(); }
    void set(std::vector<std::vector<float>>&& ch, double fs);  // nuovo file: cronologia vuota
    double fs() const { return fs_; }
    int channels() const { return int(ch_.size()); }
    size_t frames() const { return ch_.empty() ? 0 : ch_[0].size(); }
    const std::vector<std::vector<float>>& audio() const { return ch_; }

    // Applica proc alla selezione; contexto prima e dopo in secondi. Torna false (documento intatto) se proc fallisce.
    bool apply(const std::string& label, const Selection& sel, const Processor& proc, double ctxBefore, double ctxAfter,
               std::string& err);

    // Cronologia: passo 0 = file aperto. pos() = passi applicati.
    const std::vector<Step>& history() const { return hist_; }
    size_t pos() const { return pos_; }
    bool undo();
    bool redo();
    bool jump(size_t pos);
    // tratto cambiato dall'ultima operazione (per ridisegnare la vista)
    std::pair<double, double> lastChange() const { return last_; }

    View view(double t0, double t1, int cols, int rows, int channel = -1, int scale = 0, double fmin = 20) const;  // channel -1: tutti

    // Anteprima: stessa elaborazione, senza toccare il documento. out: il tratto [s0, s1) elaborato.
    bool preview(const Selection& sel, const Processor& proc, double ctxBefore, double ctxAfter,
                 std::vector<std::vector<float>>& out, size_t& s0, std::string& err, size_t* removed = nullptr) const;
    // scrive il risultato di preview come nuovo passo (apply = preview + commit: chi ha piu' thread blocca solo qui)
    // removed: campioni che out sostituisce (di serie quanti ne porta)
    void commit(const std::string& label, std::vector<std::vector<float>>&& out, size_t s0, size_t removed = size_t(-1));

private:
    bool build(const Selection& sel, const Processor& proc, double ctxBefore, double ctxAfter,
               std::vector<std::vector<float>>& out, size_t& s0, size_t& removed, std::string& err) const;
    void replace(size_t s0, size_t removed, const std::vector<std::vector<float>>& x);
    std::vector<std::vector<float>> ch_;
    double fs_ = 48000;
    std::vector<Step> hist_;
    size_t pos_ = 0;
    std::pair<double, double> last_{0, 0};
};

// Frequenza del bordo basso della riga r (r = rows: fmax) nella scala della vista
double rowFreq(int r, int rows, double fmax, int scale, double fmin);

// Moduli del motore (14) su un tratto: i parametri accendono quelli che servono. profile facoltativo.
Processor engineProcessor(const Params& p, const NoiseProfile* profile = nullptr);

// Moduli propri dell'editor
enum RepairMode { kAttenuate, kReplace, kPattern };
Processor spectralRepair(int mode, double strength /*0..1*/, double refSeconds = 0.25);
Processor gain(double db);
Processor normalize(double peakDb);
Processor fade(bool in);  // dentro la selezione, curva a coseno
Processor silence();
Processor invert();

// ---- EditMore.cpp. note (facoltativa): cosa ha trovato o fatto il modulo ("R late 0.12 ms"), per la cronologia
using Note = std::shared_ptr<std::string>;
using Progress = std::function<bool(double)>;  // 0..1; falso: interrompi

// voce separata di un blocco gia' visto: cambiare i volumi dopo un'anteprima non rifa' il calcolo
struct VoiceCache { uint64_t key = 0; std::vector<std::vector<float>> voice; };
Processor voiceIsolate(const std::string& modelExePath, double voiceDb, double restDb, std::shared_ptr<VoiceCache> cache = nullptr,
                       Progress progress = {});  // -60 dB o meno: spento

// rumore di stanza: potenza per bin di ogni canale e somiglianza col primo canale
struct Ambience {
    double fs = 0;
    int n = 0;
    std::vector<std::vector<double>> psd;  // canali x bin
    std::vector<std::vector<double>> rho;  // canali x bin, -1..1
    bool valid() const { return fs > 0 && n > 0 && !psd.empty(); }
};
Ambience learnAmbience(const Document& d, const Selection& sel);
// add: sotto l'audio; altrimenti al suo posto. Senza un'ambience imparata la prende dai momenti piu' silenziosi vicini.
Processor ambience(bool add, double levelDb, const Ambience* learned = nullptr, unsigned seed = 1);

// spettro medio (dB) in 54 bande di un sesto d'ottava da 40 Hz, solo dove c'e' suono
constexpr int kEqBands = 54;
double eqBandHz(int b);
std::vector<double> eqSpectrum(const Document& d, const Selection& sel);
// curva (dB per banda) da applicare per portare own verso ref
std::vector<double> eqCurve(const std::vector<double>& own, const std::vector<double>& ref, double amount /*0..1*/, double rangeDb);
Processor eqMatch(const std::vector<double>& ref, double amount, double rangeDb, Note note = nullptr);

Processor interpolate();  // al massimo 80 ms
double loudness(const std::vector<std::vector<float>>& ch, double fs, size_t a, size_t b);  // LUFS integrati
double truePeakDb(const std::vector<std::vector<float>>& ch, size_t a, size_t b);           // dBTP (4x)
Processor loudnessTo(double targetLufs, double ceilingDb, Note note = nullptr);
Processor azimuth(bool automatic, double delayMs /*quanto R e' in ritardo*/, double levelDb /*quanto R e' piu' forte*/, Note note = nullptr);
Processor phaseRotate(bool automatic, double degrees, Note note = nullptr);

// ---- EditThird.cpp
// sens 0..1, reduction in dB, sopra topHz non si tocca niente. Usa la stessa rete (e la stessa memoria) di VOICE ISOLATE.
Processor deRustle(const std::string& modelExePath, double sens, double reductionDb, double topHz,
                   std::shared_ptr<VoiceCache> cache = nullptr, Progress progress = {}, Note note = nullptr);
// riferimento di DE-BLEED: l'altra traccia. start: secondi da sommare al tempo del documento per trovarla.
struct Reference { std::vector<std::vector<float>> audio; double fs = 0, start = 0; };
// blockStart: dove comincia il blocco nel documento (s); lo riempie chi chiama, che conosce selezione e contesto
Processor deBleed(std::shared_ptr<const Reference> ref, double amount /*0..1*/, double reductionDb, double blockStart,
                  Progress progress = {}, Note note = nullptr);
Processor centerExtract(double centerDb, double sidesDb, double focus /*0..1*/);  // -60 dB o meno: spento
Processor deconstruct(double tonalDb, double noiseDb, double hitsDb);             // -60 dB o meno: spento
enum WowMode { kWowBoth, kWowSlow, kWowFast };
Processor wowFlutter(int mode, double amount /*0..1*/, Note note = nullptr, Progress progress = {});
// cutHz 0: cerca il taglio da solo; topHz: fin dove ricostruire
Processor spectralRecovery(double cutHz, double topHz, double levelDb, Note note = nullptr);
double findCutoff(const std::vector<std::vector<float>>& x, double fs, size_t a, size_t b);  // 0: acuti interi
// voice: finestra corta e timbro fermo. Con stretch != 1 il blocco cambia lunghezza: serve Selection::stretch uguale.
Processor timePitch(double stretch, double semitones, bool voice, Progress progress = {});

// ---- EditFourth.cpp
struct Ring { double hz, t0, t1; };  // un innesco: frequenza e da quando a quando (s)
std::vector<Ring> findRings(const std::vector<std::vector<float>>& x, double fs, double sens, bool trust = false);
// trust: c'e' una selezione fatta a mano, quindi basta una riga ferma; sul pezzo intero deve anche crescere e restare
Processor deFeedback(double sens /*0..1*/, double reductionDb, Note note = nullptr, Progress progress = {}, bool trust = false);
std::vector<std::pair<size_t, size_t>> findDropouts(const std::vector<float>& x, double fs, double sens, double maxMs);
Processor dropouts(double sens /*0..1*/, double maxMs, Note note = nullptr);
Processor guitarDenoise(double squeakDb, double pickDb, double ampDb, double sens /*0..1*/, Note note = nullptr);  // 0 dB: spento
std::vector<double> voicePitch(const std::vector<float>& x, double fs);  // Hz ogni 10 ms, 0 = niente vocale
// semitoni all'inizio, a meta' e alla fine della selezione; range: 1 = com'e', 0 = piatta, 2 = il doppio dell'espressione
Processor pitchContour(double startSt, double midSt, double endSt, double range, Note note = nullptr, Progress progress = {});
// blockStart come in DE-BLEED; offsetMs: quanto lasciarla in ritardo apposta
Processor alignTo(std::shared_ptr<const Reference> ref, bool follow, double offsetMs, double blockStart, Note note = nullptr);
struct EqCurve { double lowCut = 20, lowHz = 150, lowDb = 0, midHz = 1000, midDb = 0, midOct = 1, highHz = 6000, highDb = 0, highCut = 20000; };
double equalizerDb(const EqCurve& e, double hz);
Processor equalizer(const EqCurve& e);
enum ChannelMode { kChWidth, kChSwap, kChLeft, kChRight, kChMidSide };
Processor channels(int mode, double width /*1 = com'e'*/, double balanceDb);
enum SignalKind { kSigTone, kSigNoise, kSigSweep };
Processor signal(int kind, double hz, double levelDb, bool add, unsigned seed = 1);
// altri punti del file che somigliano alla selezione: spostamento in secondi rispetto a lei, e somiglianza 0..1
std::vector<std::pair<double, double>> findSimilar(const Document& d, const Selection& sel, double sens, std::string& err,
                                                   Progress progress = {});

// Profilo del rumore preso dal tratto selezionato (LEARN dell'editor): potenza per bin, FFT di 4096 punti.
NoiseProfile learnProfile(const Document& d, const Selection& sel);

}  // namespace edit
}  // namespace restauro
