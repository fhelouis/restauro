// FCP RESTAURO - codici dell'Audio Unit (devono coincidere con Info.plist del bundle .component).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once

#define kRestauroAUType 'aufx'
#define kRestauroAUSubtype 'Rstr'
#define kRestauroAUManufacturer 'Fcpl'
// Moduli staccati: codice per modulo (ordine di restauro::Module), anche in Info.plist (tools/gen-au-plist.py)
constexpr unsigned kRestauroAUModuleSubtype[] = {'RsCp', 'RsCk', 'RsCr', 'RsHm', 'RsPl', 'RsNs', 'RsRv', 'RsBr', 'RsEs', 'RsMo', 'RsTn', 'RsLv', 'RsPs', 'RsWd'};
#define RESTAURO_AU_BUNDLE_ID "it.felicianochiriaco.restauro.au"
#define RESTAURO_AU_VIEW_CLASS "FCPRestauroAUViewFactory"
// Proprieta' privata: puntatore al nucleo, per la finestra (stesso processo)
#define kRestauroAUPropertyCore 64000
