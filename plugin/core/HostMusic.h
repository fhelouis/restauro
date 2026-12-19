// FCP RESTAURO - la griglia musicale della DAW: tempo, metro e posizione in battute, quando la DAW li da'.
// Serve allo SPETTRO dentro la DAW: il righello dell'editor segue le battute del progetto.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once

namespace restauro {

struct HostMusic {
    double tempo = 0;  // BPM; 0: la DAW non lo da'
    double ppq = 0;    // posizione in semiminime dall'inizio del progetto (hasPos)
    double bar = 0;    // inizio di una battuta, in semiminime (hasBar): da li' le battute ogni num * 4 / den
    int num = 4, den = 4;
    bool hasPos = false, hasBar = false, hasSig = false;
    bool valid() const { return tempo > 0 && hasPos; }
    HostMusic after(double seconds) const {  // la stessa griglia qualche campione dopo (blocchi spezzati dal nucleo)
        HostMusic m = *this;
        if (valid()) m.ppq += seconds * tempo / 60.0;
        return m;
    }
};

}  // namespace restauro
