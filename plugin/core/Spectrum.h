// FCP RESTAURO - lo SPETTRO dentro la DAW: registra la traccia (CAPTURE), la si lavora con lo stesso editor dell'app
// (editor/service, editor/ui) e il plugin la suona al posto dell'originale, a tempo con il progetto (IN TRACK).
//
// CAPTURE: mentre la DAW suona, l'ingresso finisce in un anello e da li' (orologio, 33 ms) nel documento; si ferma
// quando la DAW si ferma o salta. Si ricorda il campione del progetto in cui e' cominciata.
// IN TRACK: quando la DAW passa sul tratto registrato, all'ingresso del motore entra il documento lavorato invece della
// traccia; la catena LIVE e la latenza dichiarata restano quelle, quindi il tempo e' giusto da solo.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../editor/service/EditService.h"
#include "HostMusic.h"
#include "restauro/Json.h"

namespace restauro {

class Spectrum {
public:
    explicit Spectrum(const std::string& modulePath);
    ~Spectrum();

    // ---- thread audio (mai blocchi ne' allocazioni)
    void transport(bool valid, bool playing, long long pos, const HostMusic& m = HostMusic()) { tValid_ = valid; tPlay_ = playing; tPos_ = pos; tMus_ = m; }
    void input(float* const* ch, int nch, int n);   // registra, poi mette il documento al posto della traccia
    void output(float* const* ch, int nch, int n);  // ascolto dall'editor (play, PREVIEW)

    // ---- fuori dal thread audio
    void prepare(double fs, int channels, int maxBlock);
    void attach(std::function<void(const std::string&)> emit);
    void detach();
    void handle(const std::string& json, bool unlocked);
    void tick();  // ogni 33 ms
    std::string saveState();  // oggetto JSON, vuoto se non c'e' niente di registrato
    void loadState(const JsonValue& v);
    bool recording() const { return rec_.load(); }
    double recordedSeconds() const;
    bool inTrack() const { return inTrack_.load(); }
    EditService& service() { return *svc_; }

    // posizione sconosciuta. Non -1: con la compensazione della latenza Logic comincia da campioni negativi
    static constexpr long long kNoPos = -(1LL << 62);

private:
    struct Doc {
        std::shared_ptr<const std::vector<std::vector<float>>> a;
        double fs = 0;
    };
    void emit(const std::string& s);
    void publish();
    void arm();
    void finish();
    void emitHost(bool force);

    std::unique_ptr<EditService> svc_;
    std::mutex emitMx_;
    std::function<void(const std::string&)> emit_;

    std::atomic<double> fs_{48000};
    std::atomic<int> nch_{2};
    // trasporto della DAW (scritto e letto dal thread audio) e copie per l'interfaccia
    bool tValid_ = false, tPlay_ = false;
    long long tPos_ = 0;
    HostMusic tMus_;
    std::atomic<bool> hValid_{false}, hPlay_{false};
    std::atomic<long long> hPos_{0};
    std::atomic<unsigned> blocks_{0};
    unsigned blocksSeen_ = 0;
    int idle_ = 0;

    // registrazione
    std::atomic<bool> armed_{false}, rec_{false}, done_{false}, gap_{false};
    std::vector<std::vector<float>> ring_;
    size_t ringMask_ = 0;
    std::atomic<size_t> ringW_{0}, ringR_{0};
    long long expect_ = 0;
    std::atomic<long long> recStart_{kNoPos};
    HostMusic recMus_;  // la griglia della DAW al primo campione registrato (scritta dal thread audio prima di rec_)
    std::vector<std::vector<float>> take_;

    // documento al posto della traccia
    std::atomic<bool> inTrack_{true};
    std::atomic<long long> start_{kNoPos};
    std::mutex gridMx_;
    HostMusic grid_;  // griglia della cattura in uso: va all'editor (righello) e nel progetto
    std::string gridJson();
    std::atomic<Doc*> pending_{nullptr}, trash_{nullptr};
    Doc* cur_ = nullptr;  // solo thread audio
    double mix_ = 0;
    unsigned revSent_ = 0;
    std::vector<float> aud_;

    // stato nel progetto
    std::mutex stMx_;
    std::string file_, uid_;
    unsigned fileRev_ = 0;
    std::atomic<bool> missing_{false};
    std::string hostSent_;
};

}  // namespace restauro
