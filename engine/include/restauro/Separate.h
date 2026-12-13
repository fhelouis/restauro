// FCP RESTAURO - (dal motore di FCP PRECISION) separazione della voce con HTDemucs v4 (Meta, licenza MIT): modello "vocals" di htdemucs_ft.
// Inferenza scritta qui da zero (nessuna libreria di machine learning); sul Mac i prodotti fra matrici usano
// Accelerate. Pesi in models/demucs-vocals.fcpm (convertiti con tools/convert-demucs.py).
// Uso: modulo VOICE ISOLATE dell'editor (voce da una parte, tutto il resto dall'altra).
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "restauro/Yamnet.h"

namespace restauro {

class DemucsVocals {
public:
    static constexpr int kRate = 44100;
    static constexpr int kSegment = 343980;  // 7,8 s a 44,1 kHz (segmento di addestramento)

    bool load(const std::string& modelPath, std::string& err);
    bool ok() const { return bool(net_); }

    // Voce isolata, stessa frequenza e lunghezza dell'ingresso (ricampionamento interno a 44,1 kHz).
    // Segmenti da 7,8 s sovrapposti del 25% e incrociati con finestra triangolare, come apply_model di Demucs.
    // shifts > 0: media di altrettante passate spostate nel tempo (piu' lento, leggermente migliore).
    // threads 0 = automatico. progress riceve 0..1; se torna falso si interrompe.
    bool separate(const AudioBuffer& in, AudioBuffer& vocals, std::string& err,
                  std::function<bool(double)> progress = {}, int shifts = 0, int threads = 0) const;

    // Un solo segmento di kSegment campioni a 44,1 kHz (gia' normalizzato come fa Demucs): esposto per le prove.
    void forward(const float* l, const float* r, float* vocL, float* vocR) const;

    struct Net;

private:
    std::shared_ptr<const Net> net_;
};

// Cerca models/demucs-vocals.fcpm: variabile RESTAURO_DEMUCS_MODEL, poi accanto all'eseguibile, ../models,
// ../Resources. exePath vuoto: percorso dell'eseguibile corrente. Stringa vuota se non c'e'.
std::string findDemucsModel(const std::string& exePath = "");

// Comodita': carica (una volta, poi resta in memoria) il modello trovato da findDemucsModel e separa la voce.
bool separateVocals(const AudioBuffer& in, AudioBuffer& vocals, std::string& err,
                    std::function<bool(double)> progress = {});

// Modello condiviso dal processo: caricato alla prima richiesta (circa 180 MB in memoria), poi riusato.
// exePath: file da cui cercare il modello (vuoto = eseguibile corrente; nel plugin il binario del bundle). nullptr se manca.
const DemucsVocals* sharedDemucs(const std::string& exePath = "");

}  // namespace restauro
