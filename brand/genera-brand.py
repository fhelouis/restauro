# RESTAURO · brand kit (13/12/2026). Restauro audio di FCP: app con lo spettro, plugin, assistente.
# Simbolo: la R dell'app (rame -> verderame) con la selezione sullo spettro (rettangolo tratteggiato) e la scintilla del pulito.
# Logotipo RESTAURO a tratto continuo arrotondato (stessa grammatica di DESY, SATH, CORISTA). Palette: Rame e Verderame su Ardesia.
# uso (da VIXER): python3 -I brand/restauro/genera-brand.py
import os, sys; D = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.dirname(D)); from _kit import svg, icon, build, CREAM
AMBRA, RAME, VERDE, ACQUA, ARDESIA, NOTTE, NEBBIA, AVORIO = '#E8A06E', '#C8794A', '#3FB3A0', '#7FE0CC', '#151B1E', '#0A0D0F', '#8A918F', '#EEE7D8'
def GR(i='rg', a=(22, 14), b=(100, 108), deep=False): return (f'<linearGradient id="{i}" gradientUnits="userSpaceOnUse" x1="{a[0]}" y1="{a[1]}" x2="{b[0]}" y2="{b[1]}"><stop offset="0" stop-color="{"#B96A35" if deep else AMBRA}"/>'
                     f'<stop offset=".55" stop-color="{"#9C5430" if deep else RAME}"/><stop offset="1" stop-color="{"#1F8676" if deep else VERDE}"/></linearGradient>')
def sym(c, s):  # simbolo 120 x 120 (quello di editor/ui/r.svg): c = la R, s = selezione e scintilla
    return ('<g fill="none" stroke-linecap="round" stroke-linejoin="round">'
            f'<path stroke="{c}" stroke-width="14" d="M30 102V20H60C79 20 89 32 89 46C89 60 79 71 60 71H30M62 71L93 102"/>'
            f'<rect x="66" y="78" width="40" height="30" rx="3" stroke="{s}" stroke-width="3.2" stroke-dasharray="6 4" opacity=".9"/></g>'
            f'<path d="M100 6L103 15L112 18L103 21L100 30L97 21L88 18L97 15Z" fill="{s}"/>')
def word(c):  # RESTAURO, tratto 24, altezza 12..148
    R = 'M0 148V12H42A34 34 0 0 1 42 80H0M34 80L74 148'
    S = 'M88 30C78 18 62 12 46 12C20 12 4 26 4 46C4 92 94 70 94 112C94 134 76 148 48 148C28 148 10 140 0 126'
    return (f'<g fill="none" stroke="{c}" stroke-width="24" stroke-linecap="round" stroke-linejoin="round">'
            f'<path d="{R}" transform="translate(12 0)"/><path d="M198 12H128V148H198M128 78H184"/><path d="{S}" transform="translate(234 0)"/>'
            '<path d="M364 12H464M414 12V148"/><path d="M490 148L540 12L590 148M510 100H570"/><path d="M628 12V100C628 164 720 164 720 100V12"/>'
            f'<path d="{R}" transform="translate(756 0)"/><circle cx="934" cy="80" r="68"/></g>')
FAM = '<text x="14" y="200" fill="{c}" font-family="Raleway, Inter, Helvetica, Arial, sans-serif" font-weight="700" font-size="18" letter-spacing="5">FELICIANO CHIRIACO PLUGINS</text>'
def logo(c, s, w, fam, bg=None, deep=False): return svg(1300, 250, f'<g transform="translate(20 4) scale(1.95)">{sym(c, s)}</g><g transform="translate(264 30)">{word(w)}{FAM.format(c=fam)}</g>', bg, GR(deep=deep))
files = {
 'restauro-logo-dark.svg': logo('url(#rg)', ACQUA, AVORIO, NEBBIA, ARDESIA), 'restauro-logo-light.svg': logo('url(#rg)', '#1F8676', ARDESIA, '#5A615F', CREAM, True),
 'restauro-logo-mono-light.svg': logo(CREAM, CREAM, CREAM, CREAM), 'restauro-logo-mono-dark.svg': logo(ARDESIA, ARDESIA, ARDESIA, ARDESIA),
 'restauro-symbol.svg': svg(120, 120, sym('url(#rg)', ACQUA), None, GR()),
 'restauro-logo-panel.svg': svg(1270, 230, f'<g transform="translate(0 -4) scale(1.95)">{sym("url(#rg)", ACQUA)}</g><g transform="translate(244 26)">{word(AVORIO)}</g>', None, GR()),
 'restauro-icon.svg': icon(ARDESIA, f'<g transform="translate(212 212) scale(5)">{sym("url(#rg)", ACQUA)}</g>', GR()),
}
build(D, 'restauro', 'RESTAURO', files, [('Ambra', AMBRA, 'inizio della sfumatura, moduli DAMAGE'), ('Rame', RAME, 'accento, la R'), ('Verderame', VERDE, 'fine della sfumatura, pulito'),
  ('Acqua', ACQUA, 'selezione e scintilla'), ('Ardesia', ARDESIA, 'fondo, icona'), ('Notte', NOTTE, 'fondo dell\'editor'), ('Nebbia', NEBBIA, 'testo secondario'), ('Avorio', AVORIO, 'testo')],
 'Simbolo: la R di RESTAURO con la selezione sullo spettro (rettangolo tratteggiato) e la scintilla del suono pulito. Logotipo RESTAURO a tratto continuo arrotondato, '
 'riga di famiglia Raleway 700 maiuscola. Sfumatura Ambra -> Rame -> Verderame su Ardesia, gli stessi colori dell\'app. Su chiaro la sfumatura e\' piu\' carica e la scritta e\' Ardesia; '
 'monocromi Avorio e Ardesia. Icona macOS: griglia Apple.', ink=ARDESIA)
