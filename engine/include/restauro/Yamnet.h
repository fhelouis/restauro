// FCP RESTAURO - riconoscimento (dal motore di FCP PRECISION) dei suoni con YAMNet (Google, Apache 2.0): 521 classi AudioSet
// (parlato, canto, rap, strumenti, generi musicali...). Inferenza scritta qui, senza librerie esterne.
// Il modello si carica da models/yamnet.fcpm (pesi convertiti con tools/convert-yamnet.py) e
// models/yamnet-classes.txt (un nome di classe per riga).
#pragma once
#include <string>
#include <vector>

namespace restauro {

struct AudioBuffer {
    double sampleRate = 48000;
    std::vector<float> l, r;  // per un segnale mono l e r sono uguali
    size_t frames() const { return l.size(); }
};

class Yamnet {
public:
    static constexpr int kClasses = 521;
    // Carica pesi e nomi; i nomi stanno nello stesso cartella del modello (yamnet-classes.txt).
    bool load(const std::string& modelPath, std::string& err);
    bool ok() const { return ok_; }
    const std::vector<std::string>& names() const { return names_; }
    int index(const std::string& name) const;  // -1 se il nome non esiste

    struct Result {
        int patches = 0;                     // finestre da 0,96 s analizzate
        std::vector<float> mean, max;        // per classe: media e massimo sulle finestre (0..1)
        std::vector<float> perPatch;         // patches x kClasses
    };
    // Analizza tutto il brano (mono, ricampionato a 16 kHz) a finestre consecutive da 0,96 s.
    // maxPatches > 0: se il brano e' piu' lungo, finestre distribuite uniformemente. threads 0 = tutti i core.
    Result classify(const AudioBuffer& in, int maxPatches = 400, int threads = 0) const;

    // Parti esposte per le prove
    static std::vector<float> resampleTo16k(const AudioBuffer& in);           // media L/R, filtro sinc-Kaiser
    static std::vector<float> logMel(const std::vector<float>& x16k, int& frames);  // frames x 64
    void infer(const float* patch96x64, float* out521) const;

private:
    struct Layer { int stride; int cin, cout; std::vector<float> dw, dwb, pw, pwb; };
    bool ok_ = false;
    std::vector<float> w1_, b1_;   // primo strato: [3][3][32], [32]
    std::vector<Layer> layers_;    // strati 2..14 (depthwise 3x3 + pointwise 1x1)
    std::vector<float> lw_, lb_;   // classificatore: [1024][521], [521]
    std::vector<std::string> names_;
};

// Cerca il modello: variabile RESTAURO_MODEL, poi accanto all'eseguibile (app impacchettata),
// poi ../models rispetto all'eseguibile (build/ durante lo sviluppo). Stringa vuota se non c'e'.
std::string findYamnetModel(const std::string& exePath);

}  // namespace restauro
