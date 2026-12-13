# FCP RESTAURO - dai preset di fabbrica (presets.json) genera engine/include/restauro/Presets.h e ui/presets-data.js.
# uso (da RESTAURO): python3 -I tools/gen-presets.py   (lo lancia anche make)
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import json, os, re, sys
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = json.load(open(os.path.join(H, 'presets.json'), encoding='utf-8'))
ids = re.findall(r'\{"(\w+)", "[^"]*", [-\d.]+, [-\d.]+, [-\d.]+,', open(os.path.join(H, 'engine/src/Params.cpp'), encoding='utf-8').read())
names = set()
for g in src['groups']:
    for it in g['items']:
        if it['name'] in names or it['name'] == 'Init': sys.exit('preset doppio: ' + it['name'])
        names.add(it['name'])
        for k in it['p']:
            if k not in ids: sys.exit(f'{it["name"]}: parametro sconosciuto {k}')
        if len(it['p']) > 23: sys.exit(f'{it["name"]}: piu\' di 23 valori')

def cstr(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
rows = ['        {"Init", "", "Starting values", false, {{nullptr, 0}}},']
for g in src['groups']:
    for it in g['items']:
        vals = ', '.join(f'{{{cstr(k)}, {v}}}' for k, v in it['p'].items())
        rows.append(f'        {{{cstr(it["name"])}, {cstr(g["name"][0])}, {cstr(it["d"][0])}, {"true" if it.get("fc") else "false"}, {{{vals}, {{nullptr, 0}}}}}},')
h = '''// FCP RESTAURO - preset di fabbrica. FILE GENERATO da tools/gen-presets.py (sorgente: presets.json): non modificarlo a mano.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <cstddef>
#include <string>

#include "restauro/Restauro.h"

namespace restauro {

struct PresetValue { const char* id; double value; };
struct Preset {
    const char* name;
    const char* group;
    const char* description;
    bool fc;                 // tra i preset di Feliciano Chiriaco
    PresetValue values[24];  // fino a 23 valori + chiusura; gli altri restano quelli di partenza
};

inline const Preset* presets(size_t& n) {
    static const Preset p[] = {
''' + '\n'.join(rows) + '''
    };
    n = sizeof(p) / sizeof(p[0]);
    return p;
}

inline bool applyPreset(const std::string& name, Params& out) {
    size_t n = 0;
    const Preset* ps = presets(n);
    for (size_t i = 0; i < n; ++i)
        if (name == ps[i].name) {
            out = Params();
            for (const PresetValue& v : ps[i].values) {
                if (!v.id) break;
                out.set(v.id, v.value);
            }
            return true;
        }
    return false;
}

}  // namespace restauro
'''
open(os.path.join(H, 'engine/include/restauro/Presets.h'), 'w', encoding='utf-8').write(h)
js = ('// FCP RESTAURO - preset di fabbrica. FILE GENERATO da tools/gen-presets.py (sorgente: presets.json): non modificarlo a mano.\n'
      "'use strict';\nconst FC_PRESETS = " + json.dumps(src['groups'], ensure_ascii=False, indent=1) + ';\n')
open(os.path.join(H, 'ui/presets-data.js'), 'w', encoding='utf-8').write(js)
print('preset:', len(names) + 1, '(Init compreso), di Feliciano Chiriaco:', sum(1 for g in src['groups'] for i in g['items'] if i.get('fc')))
