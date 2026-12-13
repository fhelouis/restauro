// FCP RESTAURO - servizio dell'EDITOR: documento, selezioni, moduli, ascolto, assistente, a comandi ed eventi JSON.
// Lo usano l'app (tools/restaurod.cpp, righe su stdin/stdout) e il plugin RESTAURO (plugin/core, dentro la DAW).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace restauro {

// tutti i parametri del motore con nome, intervallo e scelte (array JSON): per le interfacce
std::string paramInfosJson();

class EditService {
public:
    enum Audio { kDevice, kNull, kHost };  // scheda audio, orologio interno (prove), thread audio della DAW
    EditService(std::function<void(const std::string&)> emit, const std::string& exePath, Audio audio);
    ~EditService();
    void handle(const std::string& jsonLine);

    // ---- lato DAW (kHost)
    // ascolto dell'editor (play, preview): vero se ha scritto n campioni in l e r. Thread audio, mai blocchi.
    bool renderAudition(float* l, float* r, int n);
    // documento corrente, condiviso: cambia puntatore a ogni modifica (non dal thread audio)
    std::shared_ptr<const std::vector<std::vector<float>>> audio() const;
    double sampleRate() const;
    void setHostRunning(bool on);  // falso se la DAW, da ferma, non chiama il plugin: allora l'ascolto esce dalla scheda audio
    unsigned revision() const;  // cresce a ogni modifica del documento
    // audio registrato dalla DAW: diventa il documento (cronologia vuota)
    // start: secondi del progetto dove comincia (-1: non si sa); serve a DE-BLEED per allineare due tracce catturate
    void setAudio(std::vector<std::vector<float>>&& ch, double fs, const std::string& name, double start = -1);
    bool busy() const;
    static std::string infos();  // vedi paramInfosJson

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace restauro
