// FCP RESTAURO - misure delle finestre dei plugin.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include "../core/RestauroCore.h"
#include "WebEditor.h"

// Le stesse misure di ui/mini/mini.css: testata 30, grafica 92, scelte 33 l'una, righe di 4 manopole da 76, piede 36.
void restauroEditorSize(const restauro::RestauroCore* core, double& w, double& h, double& mw, double& mh) {
    if (core->module() < 0) { w = kRestauroEditorWidth; h = kRestauroEditorHeight; mw = 700; mh = 420; return; }
    int choices = 0, knobs = 0;
    for (int i : restauro::moduleParams(core->module())) {
        const restauro::ParamInfo& p = restauro::paramInfo(i);
        if ((p.steps == 2 || p.steps == 3) && !*p.unit) ++choices; else ++knobs;
    }
    w = 300;
    h = 30 + 92 + 33 * choices + 76 * ((knobs + 3) / 4) + 36 + 8;
    mw = w * 0.8; mh = h * 0.8;
}
