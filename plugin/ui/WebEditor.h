// FCP RESTAURO - finestra del plugin: l'interfaccia HTML (ui/) in una WKWebView collegata al nucleo (RestauroCore).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once

namespace restauro { class RestauroCore; }

// Crea la vista (NSView*, +1: chi la riceve la rilascia con restauroReleaseEditor o CFRelease).
void* restauroCreateEditor(restauro::RestauroCore* core, const char* uiDir, double width, double height);
void restauroReleaseEditor(void* view);
void restauroAttachEditor(void* view, void* parent);
void restauroResizeEditor(void* view, double width, double height);
// Cartella Resources/ui del bundle che contiene questo codice (vuota se non trovata).
const char* restauroUiDir();

// Finestra predefinita di ogni plugin: il rack per RESTAURO intero, una finestrella per i moduli staccati (ui/mini)
void restauroEditorSize(const restauro::RestauroCore* core, double& width, double& height, double& minWidth, double& minHeight);

// Dimensioni predefinite della finestra (il rack si scala sempre intero, vedi fit() in ui/app.js)
constexpr double kRestauroEditorWidth = 1054, kRestauroEditorHeight = 751;  // 0,85 x il rack 1240 x 884 (con lo SCOPE)
