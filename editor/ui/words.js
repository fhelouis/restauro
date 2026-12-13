// FCP RESTAURO - quello che si scrive a parole, in italiano o in inglese, diventa una catena di moduli.
// Tutto sul computer, senza rete: un vocabolario dei difetti, le negazioni ("non toccare i respiri"), le quantita' ("un
// po'", "troppo"), i tempi ("da 0:10 a 0:20"), gli errori di battitura. Il testo dice COSA si vuole; QUANTO lo decide la
// misura dell'assistente sull'audio. Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';
const WORDS = (() => {
  // k: modulo. it/en: come lo chiama la gente. Un'espressione per volta, dalla piu' lunga: chi prende il testo lo consuma.
  const C = [
    { k: 'isolate', free: true, re: "(?:tutto|tutto il resto|qualsiasi cosa|everything|anything|all) (?:quello che non e'?|tranne|eccetto|meno|fuorche|but|except(?: for)?|other than) (?:la |the |my )?(?:voce|voice|vocals?|speech)|(?:solo|soltanto|solamente|only|just) (?:la |the |my |our )?(?:voce|voice|vocals?|speech)|(?:senza|without|no|via|togli(?:ere|mi)?|leva(?:re)?|elimina(?:re)?|rimuov(?:i|ere)|remove|kill|take out|get rid of) (?:(?:tutta |all )?(?:la |the )?)(?:background |sotto)?(?:music\\w*|base|beat|strumenti|instruments?)|isol\\w+|music\\w* (?:di sottofondo|in sottofondo|sotto|dietro|under\\w*|behind|in the background)|background music|acappella|a cappella" },
    { k: 'novoice', free: true, re: "(?:togli(?:ere|mi)?|leva(?:re)?|elimina(?:re)?|rimuov(?:i|ere)|senza|remove|without|no|kill) (?:la |the |le |all )?(?:voce|voci|vocals?|voices?|singer|cantante)|karaoke|strumentale|instrumental" },
    { k: 'rustle', re: "(?:frusci\\w*|rumor\\w*|strusci\\w*|sfreg\\w*|noise|rustl\\w*)(?: (?:of|from|the|dei|di|del|della|delle|dai|dalla|on|sui|sulla|sul|my|his|her)){0,3} (?:vestit\\w*|camici\\w*|giacc\\w*|maglia|clothes|clothing|shirt|jacket|stoffa|fabric)|rustl\\w*|strusci\\w*|sfreg\\w*|microfono addosso|microfonino|lavalier\\w*|lapel" },
    { k: 'guitar', re: "(?:strisci\\w*|rumor\\w*|fisch\\w*|squeak\\w*|noise)(?: (?:of|from|the|delle|di|sulle|le|on|my)){0,3} (?:corde|dita|strings?|fingers?|fretboard)|(?:string|finger|fret) (?:squeak\\w*|noise)|squeak\\w*|plettro|pick noise|plettrate" },
    { k: 'plosive', re: "plosiv\\w*|esplosiv\\w*|\\bp (?:e|and) (?:le )?b\\b|(?:le|delle|the) p\\b|p[- ]?pops?|popping|pops\\b|botte (?:d'|di )aria|colpi d'aria" },
    { k: 'pause', re: "(?:rumor\\w*|noise|stanza|room)? ?(?:nelle pause|fra le frasi|tra le frasi|between (?:the )?(?:phrases|words|sentences)|in the pauses)|pause\\b|pauses\\b|silenzi\\b" },
    { k: 'bleed', re: "rientr\\w*|bleed\\w*|spill\\w*|leak\\w*|(?:si sente|entra|hear)(?: \\w+){0,3} (?:nell'|in |into |from )(?:altro|the other|l'altro|altra) (?:microfono|mic\\w*|traccia|track)" },
    { k: 'hum', re: "ronz\\w*|brusi\\w*|\\bhum\\w*|buzz\\w*|(?:50|60) ?hz|ground loop|mains|massa|rete elettrica|corrente elettrica" },
    { k: 'crackle', re: "crepit\\w*|scricchi\\w*|gracchi\\w*|crackl\\w*|puntina|graffi\\w*|vinil\\w*|vinyl|disco|dischi|78 giri|33 giri|scratch\\w*" },
    { k: 'feedback', re: "fischi\\w*|innesc\\w*|larsen|feedback|whistl\\w*|howl\\w*|squeal\\w*|ringing" },
    { k: 'dropouts', re: "buc(?:o|hi)\\b|interruzion\\w*|si interromp\\w*|salta\\b|saltano|salti\\b|a scatti|va e viene|drop ?outs?|cuts? out|cutting out|gaps?\\b|missing (?:bits|pieces|words)|glitch\\w*|manca(?:no)? (?:dei |alcuni )?pezzi" },
    { k: 'mouth', re: "saliva\\w*|bocca|labbra|lingua|schiocc\\w*|mouth\\w*|lips?\\b|smack\\w*" },
    { k: 'click', re: "\\bclic\\w*|\\btic\\b|ticchett\\w*|scatt(?:i|o)\\b|\\bclick\\w*|\\bticks?\\b|\\btock\\w*" },
    { k: 'ess', re: "\\besse\\b|\\bess(?:es)?\\b|sibil\\w*|(?:le|troppe|the|troppa) s\\b|s sounds?|sharp s\\w*|fischiano le s" },
    { k: 'breath', re: "respir\\w*|fiat[oi]\\b|breath\\w*|affann\\w*" },
    { k: 'clip', re: "distor\\w*|\\bclip\\w*|satur\\w*|overload\\w*|troppo forte in registrazione|rott[oa]\\b|spacca\\w*|peaking" },
    { k: 'wind', re: "\\bvento\\w*|\\bwind\\w*|folat\\w*|gusts?\\b" },
    { k: 'wow', re: "ondeggi\\w*|trem(?:a|ola)\\w*|velocita del nastro|wobbl\\w*|warbl\\w*|flutter|\\bwow\\b|nastro (?:storto|rovinato|lento)|stonato il nastro|speed (?:drift|changes)" },
    { k: 'recovery', re: "telefon\\w*|al cellulare|videochiamat\\w*|videocall\\w*|video call|whats ?app|\\bzoom\\b|skype|\\bteams\\b|\\bmeet\\b|phone\\w*|\\bcall\\b|\\bmp3\\b|bassa qualita|low quality|bad quality|compress\\w* male|voip|robot\\w*" },
    { k: 'reverb', re: "riverb\\w*|\\beco\\b|\\becho\\w*|stanza|stanz\\w*|\\broom\\w*|reverb\\w*|lontan[oa]\\b|distant|far away|rimbomb\\w*|chiesa|church|bagno|bathroom|capannone" },
    { k: 'noise', re: "rumor\\w*|soffi\\w*|frusci\\w*|\\bhiss\\w*|\\bnois\\w*|static\\b|condizionat\\w*|ventol\\w*|ventilator\\w*|\\bfans?\\b|air ?con\\w*|\\bhvac\\b|traffic\\w*|sottofondo|computer|fondo sporco|sporc[oa]\\b" },
    { k: 'boom', re: "cup[oa]\\b|boom\\w*|mudd\\w*|\\bmud\\b|impastat\\w*|troppi bassi|troppo basso intorno|too much (?:bass|low end)|rimbombante|gonfi[oa]\\b" },
    { k: 'thin', re: "sottil\\w*|\\bvuot[oa]\\b|\\bthin\\b|tinny|senza corpo|pochi bassi|no body|lacks? body" },
    { k: 'dull', re: "ovattat\\w*|chius[oa]\\b|spent[oa]\\b|opac[oa]\\b|muffl\\w*|\\bdull\\b|\\bdark\\b|scur[oa]\\b|poco chiar\\w*|non si capisc\\w*|hard to understand|unintelligible|intelligibil\\w*" },
    { k: 'harsh', re: "aspr[oa]\\b|strident\\w*|stridul\\w*|tagliente|fastidios\\w*|harsh\\w*|shrill|piercing|metallic\\w*|troppi (?:acuti|alti)|too much (?:treble|highs)" },
    { k: 'warm', re: "cald[oa]\\b|calor\\w*|\\bcorpo\\b|corpos\\w*|pien[oa]\\b|\\bwarm\\w*|\\bbody\\b|fuller|\\bfull\\b|rich(?:er)?\\b|profond\\w*|\\bdeep\\w*" },
    { k: 'bright', re: "chiar\\w*|brillant\\w*|\\baria\\b|arios\\w*|presen(?:te|za|ce)|nitid\\w*|lumin\\w*|bright\\w*|\\bclear\\w*|crisp\\w*|\\bair(?:y|ier)?\\b|sparkl\\w*|definit\\w*" },
    { k: 'louder', re: "piu forte|alza(?:re|mi|lo|la)?\\b|alzare|volume basso|troppo bass[oa]\\b|basso di volume|louder|turn (?:it )?up|too (?:quiet|low)|\\bquiet\\b|si sente poco|non si sente bene|podcast|spotify|youtube|apple podcasts?|broadcast|televis\\w*|\\btv\\b|audiolibr\\w*|audiobook\\w*|\\blufs\\b|per la radio|for (?:the )?radio|normalizz\\w*|normali[sz]e" },
    { k: 'level', re: "livell\\w*|uniform\\w*|costante|stesso volume|volume\\b|sal[ie] e scend\\w*|si alza e si abbassa|a volte (?:piano|forte)|levell?\\w*|\\beven\\b|consistent|ups? and downs?|balanced?\\b|equilibrat\\w*" },
    { k: 'azimuth', re: "nastro|cassett\\w*|\\btapes?\\b|bobin\\w*|reel\\w*" },
    { k: 'mono', re: "in mono\\b|to mono\\b|\\bmono\\b" },
    { k: 'addverb', re: null }
  ];
  for (const c of C) if (c.re) c.rx = new RegExp(c.re, 'g');
  const KEEP = /\bnon (?:mi |ti |lo |la |li |le |gli )?(?:tocc\w+|toglie\w*|cambi\w*|leva\w*|rimuov\w*|modific\w+|elimin\w*|tagli\w*|perde\w*)|\b(?:lascia\w*|manten\w+|mantien\w+|tieni\w*|conserva\w*|preserva\w*)\b|\bsenza (?:tocc\w+|toglie\w+|perde\w+|rovin\w+|cambi\w+|modific\w+|tagli\w+|levar\w+)|\b(?:don't|dont|do not|never) (?:touch|remove|change|cut|take|kill|lose|clean)\w*|\b(?:leave|keep|preserve)\b|\bwithout (?:touching|removing|losing|changing|cutting|killing|hurting)/g;
  const NONE = /\bnon (?:c'e|ci sono|ha|ce)\b|\bthere(?:'s| is| are| isn't| aren't) (?:no|any|not)\b|\bit has no\b/g;
  const WANT = /\b(?:togli\w*|leva\w*|elimina\w*|rimuov\w*|pulisc\w*|pulir\w*|pulit\w*|ripuli\w*|riduc\w*|ridurre|abbassa\w*|attenu\w*|sistema\w*|corregg\w*|aggiusta\w*|c'e|ci sono|sento|si sent\w+|voglio|vorrei|rend\w+|fa(?:i|lla|llo|mmela|mmelo)|remove\w*|take|get rid|clean\w*|reduc\w*|fix\w*|there's|there is|there are|i hear|i want|make|lower|kill|repair\w*)\b/g;
  const STOP = /[.;!?\n]|\b(?:ma|pero|but|however|invece|poi|then)\b/g;
  const STRONG = /^(?:molt|tant|tropp|fort|complet|total|tutt|massim|parecch|very|much|lots?$|heav|strong|max|really|bad|all$|terribil|orribil|assurd|huge)/, LIGHT = /^(?:poc|po$|po'|legger|liev|appena|piccol|slight|little|bit$|gentl|light|soft|subtle|small|mild)/;
  const LESS = /^(?:meno|tropp|less|too|eccessiv)/, MORE = /^(?:piu|more|bit|po|poco)$/;
  const VOC = 'ronzio rumore rumori fruscio riverbero rimbombo respiri respiro distorsione distorto distorta fischio fischi plosive sibilanti scricchiolio crepitio musica sottofondo vento chitarra brillante calda caldo telefono telefonata videochiamata podcast saliva livello uniforme ovattata ovattato chiara chiaro pulita toccare togliere lasciare silenzio interruzioni background noise reverb breaths breathing distorted distortion clicks crackle whistle feedback plosives sibilance louder brighter warmer muffled guitar clothes remove voice vocals without quiet'.split(' ');
  const dist = (a, b) => { const p = [...Array(b.length + 1).keys()]; for (let i = 1; i <= a.length; i++) { let q = p[0]; p[0] = i; for (let j = 1; j <= b.length; j++) { const t = p[j]; p[j] = Math.min(p[j] + 1, p[j - 1] + 1, q + (a[i - 1] === b[j - 1] ? 0 : 1)); q = t; } } return p[b.length]; };
  const plain = s => [...s].map(c => { const n = c.normalize('NFD')[0].toLowerCase(); return /[’‘`´]/.test(c) ? "'" : n.length === 1 ? n : ' '; }).join('');
  const IT = /\b(?:il|lo|la|gli|le|un|una|di|del|della|che|e|non|per|con|troppo|piu|voce|voglio|togli|c'e|ci|sento|rumore|ronzio|solo|senza|questa|questo|traccia|nelle|alla|in|metti\w*|alza|abbassa)\b/g, EN = /\b(?:the|a|an|of|and|is|it|there|too|much|more|noise|remove|voice|want|make|with|without|only|this|that|my|in|don't|keep|clean|track|for|add|some|voices?|please|sounds?|remove|louder|softer)\b/g;
  const num = s => parseFloat(s.replace(',', '.'));
  const clock = (a, b) => b != null ? +a * 60 + num(b) : num(a);

  function understand(text, ui) {
    const raw = String(text || ''), p = plain(raw);
    const ni = (p.match(IT) || []).length, ne = (p.match(EN) || []).length, lang = ni === ne ? ui || 'it' : ni > ne ? 'it' : 'en';
    // parole, con gli errori di battitura corretti (solo quelle che nessuna regola riconosce)
    const tk = []; { const r = /[a-z0-9'àèéìòù]+/g; let m; while ((m = r.exec(p))) tk.push({ w: m[0], a: m.index, b: m.index + m[0].length }); }
    const known = w => VOC.includes(w) || C.some(c => c.rx && (c.rx.lastIndex = 0, c.rx.test(w))) || [KEEP, WANT].some(r => (r.lastIndex = 0, r.test(w)));
    const NUM = { un: 1, uno: 1, una: 1, one: 1, due: 2, two: 2, tre: 3, three: 3, quattro: 4, four: 4, cinque: 5, five: 5, sei: 6, six: 6, sette: 7, seven: 7, dieci: 10, ten: 10, dodici: 12, twelve: 12, venti: 20, twenty: 20 };
    let t = '', at = 0; const fixes = []; tk.forEach((k, i) => { if (NUM[k.w] && tk[i + 1] && /^(?:semiton|db|second)/.test(tk[i + 1].w)) k.w = String(NUM[k.w]); });
    for (const k of tk) {
      t += p.slice(at, k.a); k.p = t.length; let w = k.w;
      if (w.length >= 6 && !known(w)) { let best = null, bd = w.length >= 9 ? 3 : 2; for (const v of VOC) if (Math.abs(v.length - w.length) < bd) { const d = dist(w, v); if (d < bd) { bd = d; best = v; } } if (best && best.slice(0, 2) === w.slice(0, 2)) { fixes.push([w, best]); w = best; } }
      t += w; k.q = t.length; k.n = w; at = k.b;
    }
    t += p.slice(at);
    const R = (rx, f) => { rx.lastIndex = 0; let m; while ((m = rx.exec(t))) { f(m); if (!m[0].length) rx.lastIndex++; } };
    // dove si vuole togliere, dove si vuole lasciare
    const mark = [{ p: -1, m: 'want' }], keeps = [];
    R(KEEP, m => { keeps.push([m.index, m.index + m[0].length]); mark.push({ p: m.index, m: 'keep' }); });
    R(NONE, m => { keeps.push([m.index, m.index + m[0].length]); mark.push({ p: m.index, m: 'none' }); });
    R(WANT, m => { if (!keeps.some(k => m.index >= k[0] && m.index < k[1])) mark.push({ p: m.index, m: 'want' }); });
    R(STOP, m => mark.push({ p: m.index, m: 'want' }));
    R(/,/g, m => mark.push({ p: m.index, m: 'comma' }));
    mark.sort((a, b) => a.p - b.p);
    const modeAt = x => { let m = 'want'; for (const k of mark) { if (k.p > x) break; if (k.m === 'comma') { if (m === 'none') m = 'want'; } else m = k.m; } return m; };
    const segOf = x => { let a = 0, b = t.length; R(STOP, m => { if (m.index < x) a = Math.max(a, m.index); else b = Math.min(b, m.index); }); return [a, b]; };
    const around = (a, b, nb, na) => { const [s0, s1] = segOf(a), i = tk.findIndex(k => k.q > a), j = tk.findIndex(k => k.p >= b), r = []; for (let x = Math.max(0, i - nb); x < i; x++) if (tk[x].p >= s0) r.push(tk[x].n); const bef = r.length; for (let x = j < 0 ? tk.length : j; x < Math.min(tk.length, (j < 0 ? tk.length : j) + na); x++) if (tk[x].q <= s1) r.push(tk[x].n); return { bef: r.slice(0, bef), all: r }; };
    const out = { text: raw, lang, want: [], keep: [], only: false, fixes, sel: null, target: null, intent: 0, strength: 1, pitch: 0, time: 100, gain: 0, notes: [], none: [] };
    const used = [];
    // numeri che dicono gia' tutto: tempo, intonazione, velocita', volume
    const eat = (rx, f) => R(rx, m => { if (!used.some(u => m.index < u[1] && m.index + m[0].length > u[0])) { if (f(m) !== false) used.push([m.index, m.index + m[0].length]); } });
    const T = '(\\d{1,3})(?::(\\d{1,2}(?:[.,]\\d+)?)|(?:[.,]\\d+)?)? ?(?:secondi|secondo|sec|seconds?|s)?\\b';
    eat(new RegExp(`(?:dal?|dai|tra|fra|from|between)(?: il| i| the)?(?: secondo| secondi| minuto| second| minute)? ?${T} ?(?:al?|e|ai|to|and|until|fino a|-)(?: il| i| the)?(?: secondo| minuto| second)? ?${T}`, 'g'), m => { const a = clock(m[1], m[2]), b = clock(m[3], m[4]); if (!(b > a)) return false; out.sel = { t0: a, t1: b }; });
    eat(/(-?\d+(?:[.,]\d+)?) ?(?:semiton\w*|semitones?|st)\b( (?:piu )?(?:giu|sotto|bass\w*|down|lower))?/g, m => { const b = around(m.index, m.index + m[0].length, 4, 3).all.join(' '); const dn = m[2] || /\b(?:giu|bass\w*|abbassa\w*|down|lower|scend\w*)\b/.test(b); out.pitch = Math.max(-12, Math.min(12, (dn ? -1 : 1) * num(m[1]))); });
    eat(/\b(mezzo tono|half (?:a )?(?:tone|step)|un tono|a whole (?:tone|step))\b/g, m => { const dn = /\b(?:giu|bass\w*|abbassa\w*|down|lower|scend\w*)\b/.test(around(m.index, m.index + m[0].length, 4, 3).all.join(' ')); out.pitch = (dn ? -1 : 1) * (/mezzo|half/.test(m[0]) ? 1 : 2); });
    eat(/(\d+(?:[.,]\d+)?) ?% ?(?:piu )?(veloc\w*|lent\w*|fast\w*|slow\w*)/g, m => { const x = num(m[1]); out.time = /^(?:vel|fast)/.test(m[2]) ? 100 / (1 + x / 100) : 100 * (1 + x / 100); });
    eat(/(?:piu|more|un po' piu|a bit|leggermente piu)? ?\b(lent[oaie]\w*|slower|veloce|faster)\b/g, m => { if (out.time === 100) out.time = /^(?:l|s)/.test(m[1]) ? 110 : 91; });
    eat(/(alza\w*|abbassa\w*|raise|lower|turn (?:it )?(?:up|down)|\+|-)[^.,;\d]{0,24}?(\d+(?:[.,]\d+)?) ?db\b/g, m => { out.gain = (/^(?:abb|low|-)|down/.test(m[1]) ? -1 : 1) * num(m[2]); });
    eat(/-? ?(\d{1,2}(?:[.,]\d+)?) ?lufs/g, m => { out.target = -num(m[1]); });
    eat(/\b(?:piu|more|aggiung\w*|add|metti(?:ci)?)(?: \w+){0,2} (?:riverbero|reverb|eco|echo)\b/g, m => { if (/\bc'e\b|there|\bsento\b|hear/.test(around(m.index, m.index + m[0].length, 3, 0).bef.join(' '))) return false; out.notes.push('addverb'); });
    for (const c of C) {
      if (!c.rx) continue;
      R(c.rx, m => {
        const a = m.index + (m[0].length - m[0].trimStart().length), b = m.index + m[0].length;
        if (b <= a || used.some(u => a < u[1] && b > u[0])) return;
        const mode = c.free ? 'want' : modeAt(a), ctx = around(a, b, 3, 2), it = { k: c.k, quote: quote(a, b), amt: 1, sign: 1 };
        used.push([a, b]);
        if (mode === 'none') { out.none.push(c.k); return; }
        if (mode === 'keep') { out.keep.push(it); return; }
        const near = ctx.all.concat(tk.filter(k => k.p >= a && k.q <= b).map(k => k.n));
        if (near.some(w => LIGHT.test(w))) it.amt = .65; if (near.some(w => STRONG.test(w))) it.amt = 1.4;
        if (ctx.bef.some(w => LESS.test(w)) && !ctx.bef.some(w => /^(?:piu|more)$/.test(w))) it.sign = -1;
        out.want.push(it);
      });
    }
    function quote(a, b) { const i = tk.find(k => k.q > a), j = [...tk].reverse().find(k => k.p < b); return i && j ? raw.slice(i.a, j.b) : t.slice(a, b); }
    // significati che dipendono dal resto della frase
    const has = k => out.want.some(w => w.k === k);
    out.only = /\b(?:solo|soltanto|solamente|only|just|nient'altro|nothing else)\b/.test(t) && !(has('isolate') && /\b(?:solo|soltanto|only|just) (?:la |the |my )?(?:voce|voice|vocals?|speech)/.test(t) && !/nient'altro|nothing else/.test(t));
    out.clean = /\b(?:pulisc\w*|pulir\w*|pulit\w*|ripuli\w*|restaur\w*|clean\w*|restor\w*|fix it|sistema\w*)\b/.test(t);
    if (/\b(?:cant\w+|canzon\w*|singer|singing|vocals?|song|rapp\w*)\b/.test(t)) out.intent = 2;
    if (/\b(?:intervist\w*|parlat\w*|dialog\w*|podcast\w*|speaker|interview\w*|speech|talking|audiolibr\w*|audiobook\w*|telefonat\w*|lezione|conferenza|predica|omelia|sermon|lecture)\b/.test(t)) out.intent = 1;
    if (!out.intent && /\b(?:chitarr\w*|piano\w*|batteri\w*|orchestr\w*|concert\w*|band|guitar\w*|drums?|music\w*|brano)\b/.test(t) && !has('isolate')) out.intent = 3;
    if (/\b(?:vinil\w*|vinyl|dischi?|78 giri|archiv\w*|nastr\w*|cassett\w*|tapes?|reels?)\b/.test(t) && out.intent !== 1) out.intent = 4;
    if (/\b(?:delicat\w*|natural\w*|gentl\w*|subtl\w*|leggermente)\b/.test(t)) out.strength = 0;
    if (/\b(?:al massimo|aggressiv\w*|il piu possibile|as much as possible|maximum|completamente|perfett\w*)\b/.test(t)) out.strength = 2;
    if (out.target == null) { if (/\b(?:audiolibr|audiobook)/.test(t)) out.target = -19; else if (/\b(?:televis\w*|tv|broadcast)\b/.test(t)) out.target = -23; else if (/\b(?:spotify|youtube)\b/.test(t)) out.target = -14; else if (has('louder')) out.target = -16; }
    // il disco ha anche i clic; "nastro" da solo non dice cosa non va
    if (has('crackle') && !has('click') && /\b(?:vinil|vinyl|disc|78|33)/.test(t)) out.want.push({ k: 'click', quote: out.want.find(w => w.k === 'crackle').quote, amt: 1, sign: 1 });
    if (/chitarr|guitar/.test(t) && !has('guitar') && /\b(?:ditat|corde|strings)\b/.test(t)) out.want.push({ k: 'guitar', quote: 'guitar', amt: 1, sign: 1 });
    const seen = {}; out.want = out.want.filter(w => { const q = seen[w.k]; if (q) { if (Math.abs(w.amt - 1) > Math.abs(q.amt - 1)) q.amt = w.amt; return false; } seen[w.k] = w; return true; });
    // "la esse e' aspra": l'aggettivo parla della esse, non di tutta la voce
    if (has('ess') && has('harsh') && /\b(?:esse|ess|esses|s|sibil\w*)(?: \w+){0,3} (?:aspr|strid|harsh|shrill|pierc|tagli|fastid)/.test(t)) out.want = out.want.filter(w => w.k !== 'harsh');
    // un punto preciso o un'operazione sola: il resto si propone ma non si accende
    out.narrow = !out.clean && (!!out.sel || ((out.pitch || out.gain || out.time !== 100 || out.want.length) && out.want.every(w => ['mono', 'novoice', 'louder'].includes(w.k))));
    out.empty = !out.want.length && !out.keep.length && !out.clean && !out.sel && out.time === 100 && !out.pitch && !out.gain && out.target == null && !out.notes.length && !out.none.length;
    return out;
  }

  // ordine in cui si lavora: prima i pezzi rotti, poi cio' che copre, poi il colore, alla fine il volume
  const ORDER = ['dropouts', 'clip', 'click', 'crackle', 'hum', 'feedback', 'azimuth', 'wow', 'isolate', 'bleed', 'rustle', 'plosive', 'wind', 'guitar', 'noise', 'reverb', 'breath', 'ess', 'mouth', 'recovery', 'eq', 'tone', 'pause', 'level', 'contour', 'timepitch', 'channels', 'gain', 'loudness'];
  const AMT = { noise: 'noiseRed', reverb: 'verbRed', hum: 'humAmount', click: 'clickSens', crackle: 'crackSens', mouth: 'mouthSens', plosive: 'plosRange', ess: 'essRange', breath: 'breathRed', wind: 'windRed', level: 'levelStrength' };
  // u: quello che si e' scritto; ev: la risposta dell'assistente dopo l'ascolto (parametri misurati). Ne esce una catena.
  function chain(u, ev, plugin) {
    const rp = ev ? ev.params : {}, steps = [], msg = [], L = u.lang, say = (it, en) => msg.push(L === 'it' ? it : en);
    const kept = k => u.keep.some(x => x.k === k), get = k => steps.find(s => s.k === k);
    const defs = k => { const v = {}; for (const p of MODMAP[k].p) { const i = info(MODMAP[k], p); v[i.id] = i.def; } return v; };
    const eng = k => { const v = defs(k); for (const p of MODMAP[k].p) if (rp[p] != null && rp[ONPARAM[k]] > .5) v[p] = rp[p]; return v; };
    const put = (k, v, w, on = true) => { let s = get(k); if (!s) { s = { k, v: v || defs(k), on, why: [] }; steps.push(s); } else Object.assign(s.v, v || {}); if (w) s.why.push(w.quote); s.heard = !w && s.heard !== false; if (w) s.heard = false; return s; };
    const scale = (k, v, a) => { const id = AMT[k]; if (!id || a === 1) return; const i = info(MODMAP[k], id); v[id] = Math.min(i.max, Math.max(i.min, v[id] * a)); };
    const tone = (w, o) => { const s = put('tone', get('tone') ? null : eng('tone'), w); for (const id in o) s.v[id] = clamp((s.v[id] || 0) + o[id] * w.amt * w.sign, info(MODMAP.tone, id).min, info(MODMAP.tone, id).max); };
    for (const w of u.want) switch (w.k) {
      case 'isolate': put('isolate', null, w); break;
      case 'novoice': put('isolate', { voice: -60, rest: 0 }, w); break;
      case 'warm': case 'thin': tone(w.k === 'thin' ? { ...w, sign: 1 } : w, { toneLows: 30 }); break;
      case 'bright': tone(w, { toneHighs: 30 }); break;
      case 'dull': if (ev && ev.cutoff) put('recovery', null, w); else tone({ ...w, sign: 1 }, { toneHighs: 32 }); break;
      case 'harsh': tone({ ...w, sign: 1 }, { toneHighs: -28 }); break;
      case 'boom': tone({ ...w, sign: 1 }, { toneBoom: 45 }); break;
      case 'recovery': if (ev && !ev.cutoff) { tone({ ...w, sign: 1 }, { toneHighs: 20 }); say('gli acuti ci sono tutti: invece di ricostruirli li schiarisco un po\'', 'the highs are all there: I lift them a little instead of rebuilding them'); } else put('recovery', null, w); break;
      case 'louder': break;
      case 'mono': put('channels', { mode: 0, width: 0, balance: 0 }, w); break;
      case 'guitar': put('guitar', { squeak: 18 * w.amt, pick: /plettr|pick/i.test(w.quote) ? 10 : 0 }, w); break;
      case 'feedback': case 'dropouts': case 'rustle': { const s = put(w.k, null, w); s.v.sens = clamp(50 * w.amt, 0, 100); break; }
      case 'azimuth': put('azimuth', null, w); break;
      case 'wow': put('wow', null, w); break;
      case 'bleed': say('per togliere il rientro apri anche l\'altra traccia e usa Bleed: da solo non posso sapere da dove viene', 'to take out the leak, open the other track too and use Bleed: I cannot know where it comes from'); break;
      case 'pause': { const v = eng('pause'); put('pause', v, w); break; }
      default: if (MODMAP[w.k]) { const v = eng(w.k); scale(w.k, v, w.amt); if (w.k === 'hum') { const m = /(50|60) ?hz/i.exec(u.text); if (m) v.humFreq = +m[1]; } put(w.k, v, w); if (w.k === 'reverb' && /rimbomb/i.test(w.quote)) tone({ ...w, sign: 1, quote: w.quote }, { toneBoom: 30 }); }
    }
    if (u.time !== 100) { if (plugin) say('nella DAW la durata la decide il progetto: la velocita\' si cambia nell\'app', 'inside a DAW the project decides the length: change speed in the app'); else put('timepitch', { time: clamp(u.time, 50, 200), pitch: u.pitch, mode: u.intent === 3 ? 1 : 0 }, { quote: L === 'it' ? 'velocità' : 'speed' }); }
    else if (u.pitch) put('timepitch', { time: 100, pitch: u.pitch, mode: u.intent === 3 ? 1 : 0 }, { quote: (u.pitch > 0 ? '+' : '') + u.pitch + ' st' });
    if (u.gain) put('gain', { db: clamp(u.gain, -36, 36) }, { quote: (u.gain > 0 ? '+' : '') + u.gain + ' dB' });
    if (u.target != null) put('loudness', { target: clamp(u.target, -36, -6), ceiling: -1 }, u.want.find(w => w.k === 'louder') || { quote: u.target + ' LUFS' });
    // quello che ha sentito l'assistente e che non e' stato nominato
    if (ev && !u.only) for (const k of chainOf(rp)) if (!get(k) && !kept(k) && !u.none.includes(k) && !(u.target != null && k === 'level' && u.want.length)) put(k, eng(k), null, !u.narrow).heard = true;
    if (ev && ev.voiceAndMusic && !get('isolate') && !u.only && u.intent < 2) { const s = put('isolate', null, null, false); s.heard = true; s.tip = L === 'it' ? 'con la voce c\'è musica' : 'there is music with the voice'; }
    if (ev && ev.cutoff && !get('recovery') && !u.only) { const s = put('recovery', null, null, false); s.heard = true; s.tip = (L === 'it' ? 'gli acuti si fermano a ' : 'the highs stop at ') + (ev.cutoff / 1000).toFixed(1) + ' kHz'; }
    for (const x of u.keep) { const i = steps.findIndex(s => s.k === x.k && s.heard); if (i >= 0) steps.splice(i, 1); if (x.k === 'reverb' || x.k === 'noise') continue; }
    if (u.notes.includes('addverb')) say('RESTAURO toglie il riverbero, non lo aggiunge: per quello c\'è NAVATA', 'RESTAURO takes reverb away, it does not add it: NAVATA does');
    if (u.keep.length) say('non tocco: ' + u.keep.map(x => '«' + x.quote + '»').join(', '), 'I leave alone: ' + u.keep.map(x => '“' + x.quote + '”').join(', '));
    if (u.sel) say(`lavoro solo da ${fmtS(u.sel.t0)} a ${fmtS(u.sel.t1)}`, `I work only from ${fmtS(u.sel.t0)} to ${fmtS(u.sel.t1)}`);
    if (u.fixes.length) say('ho letto ' + u.fixes.map(f => `«${f[0]}» come «${f[1]}»`).join(', '), 'I read ' + u.fixes.map(f => `“${f[0]}” as “${f[1]}”`).join(', '));
    if (u.empty) say('non ho capito la richiesta: prova a dire cosa dà fastidio (ronzio, stanza, fruscio…) e come la vuoi. Intanto ti propongo quello che ho sentito', 'I did not understand the request: try saying what bothers you (hum, room, hiss…) and how you want it. Meanwhile, here is what I heard');
    steps.sort((a, b) => ORDER.indexOf(a.k) - ORDER.indexOf(b.k));
    return { steps, msg, lang: L };
  }
  const fmtS = t => Math.floor(t / 60) + ':' + String(Math.round(t % 60 * 10) / 10).padStart(2, '0');
  return { understand, chain };
})();
