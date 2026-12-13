// FCP RESTAURO - preset di fabbrica. FILE GENERATO da tools/gen-presets.py (sorgente: presets.json): non modificarlo a mano.
'use strict';
const FC_PRESETS = [
 {
  "name": [
   "Dialogue",
   "Dialogo"
  ],
  "items": [
   {
    "fc": true,
    "name": "Dialogue cleanup",
    "d": [
     "Everyday voice cleanup: hiss down, pops and harsh esses tamed",
     "Pulizia di tutti i giorni: fruscio giù, scoppi ed esse dure domati"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 12,
     "plosOn": 1,
     "essOn": 1,
     "essThresh": 2,
     "essRange": 4
    }
   },
   {
    "name": "Noisy location",
    "d": [
     "Outdoor or noisy room: strong noise reduction, smoother",
     "Esterno o stanza rumorosa: riduzione forte, più morbida"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 20,
     "noiseSmooth": 75,
     "noiseThresh": 2,
     "plosOn": 1,
     "plosRange": 16
    }
   },
   {
    "fc": true,
    "name": "Echoey room",
    "d": [
     "Voice recorded in a reflective room: less room, less noise",
     "Voce registrata in una stanza che rimbomba: meno stanza, meno rumore"
    ],
    "p": {
     "verbOn": 1,
     "verbRed": 10,
     "verbTime": 0.8,
     "noiseOn": 1,
     "noiseRed": 8
    }
   },
   {
    "fc": true,
    "name": "Podcast polish",
    "d": [
     "Spoken word ready to publish: noise, mouth clicks, breaths, pops, esses, tone and an even level",
     "Parlato pronto da pubblicare: rumore, schiocchi, respiri, scoppi, esse, timbro e volume uniforme"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 10,
     "mouthOn": 1,
     "breathOn": 1,
     "breathMode": 1,
     "breathBelow": 24,
     "plosOn": 1,
     "essOn": 1,
     "essRange": 4,
     "toneOn": 1,
     "levelOn": 1,
     "levelStrength": 60
    }
   },
   {
    "fc": true,
    "name": "Voice-over ready",
    "d": [
     "Narration at -18 LUFS: clean, natural tone, level ridden, quiet pauses",
     "Voce narrante a -18 LUFS: pulita, timbro naturale, volume guidato, pause silenziose"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 12,
     "mouthOn": 1,
     "mouthSens": 55,
     "breathOn": 1,
     "breathMode": 1,
     "breathBelow": 30,
     "plosOn": 1,
     "essOn": 1,
     "essRange": 4,
     "toneOn": 1,
     "levelOn": 1,
     "levelStrength": 70,
     "levelTarget": 1,
     "levelLufs": -18,
     "pauseOn": 1,
     "pauseDepth": -24
    }
   },
   {
    "name": "Interview",
    "d": [
     "Two voices at different distances: level evened out, room down between answers",
     "Due voci a distanze diverse: volume pareggiato, stanza giù fra le risposte"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 10,
     "levelOn": 1,
     "levelStrength": 75,
     "levelSpeed": 1.5,
     "pauseOn": 1,
     "pauseDepth": -12,
     "pauseMin": 0.4,
     "toneOn": 1
    }
   },
   {
    "name": "Phone call rescue",
    "d": [
     "Phone or old MP3 voice: highs rebuilt, body back, noise down",
     "Voce da telefono o da vecchio MP3: alte ricostruite, corpo che ritorna, rumore giù"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 12,
     "toneOn": 1,
     "toneLows": 70,
     "toneHighs": 80,
     "toneBoom": 30,
     "levelOn": 1
    }
   },
   {
    "name": "Video call",
    "d": [
     "Laptop or phone recordings: noise, room and clipped peaks",
     "Registrazioni da portatile o telefono: rumore, stanza e picchi tagliati"
    ],
    "p": {
     "clipOn": 1,
     "clipLevel": -1,
     "noiseOn": 1,
     "noiseRed": 15,
     "verbOn": 1,
     "verbRed": 8,
     "verbTime": 0.6
    }
   }
  ]
 },
 {
  "name": [
   "Vocals",
   "Voce"
  ],
  "items": [
   {
    "fc": true,
    "name": "Vocal cleanup",
    "d": [
     "Sung or rapped vocal before the mix: gentle, keeps the air",
     "Voce cantata o rappata prima del mix: delicato, l'aria resta"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 8,
     "noiseSmooth": 70,
     "plosOn": 1,
     "plosRange": 10,
     "breathOn": 1,
     "breathRed": 6
    }
   },
   {
    "fc": true,
    "name": "Mouth clicks",
    "d": [
     "Lip smacks and mouth noise on close-mic vocals",
     "Schiocchi di labbra e rumori di bocca sulle voci registrate vicine"
    ],
    "p": {
     "mouthOn": 1,
     "mouthSens": 60,
     "crackOn": 1,
     "crackSens": 40
    }
   },
   {
    "name": "Breaths down",
    "d": [
     "Breaths lowered by 10 dB, never cut",
     "Respiri abbassati di 10 dB, mai tagliati"
    ],
    "p": {
     "breathOn": 1,
     "breathRed": 10,
     "breathSens": 55
    }
   },
   {
    "name": "Breaths under the voice",
    "d": [
     "Each breath kept 24 dB under the voice around it",
     "Ogni respiro tenuto 24 dB sotto la voce intorno"
    ],
    "p": {
     "breathOn": 1,
     "breathMode": 1,
     "breathBelow": 24
    }
   },
   {
    "name": "Gentle rider",
    "d": [
     "Vocal level ridden slowly before the compressor",
     "Volume della voce guidato piano prima del compressore"
    ],
    "p": {
     "levelOn": 1,
     "levelStrength": 40,
     "levelSpeed": 1.5,
     "levelPeaks": 30
    }
   }
  ]
 },
 {
  "name": [
   "Music",
   "Musica"
  ],
  "items": [
   {
    "name": "Gentle hiss",
    "d": [
     "Light hiss reduction on finished music",
     "Poco fruscio in meno su musica finita"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 6,
     "noiseSmooth": 80
    }
   },
   {
    "name": "Live recording",
    "d": [
     "Concert or rehearsal: noise, clicks and clipped peaks",
     "Concerto o prova: rumore, click e picchi tagliati"
    ],
    "p": {
     "clipOn": 1,
     "clipLevel": -0.5,
     "clickOn": 1,
     "clickSens": 40,
     "noiseOn": 1,
     "noiseRed": 8,
     "noiseSmooth": 70
    }
   }
  ]
 },
 {
  "name": [
   "Archive",
   "Archivio"
  ],
  "items": [
   {
    "fc": true,
    "name": "Vinyl",
    "d": [
     "Records: clicks, crackle and surface hiss",
     "Dischi: click, crepitio e fruscio di superficie"
    ],
    "p": {
     "clickOn": 1,
     "clickSens": 55,
     "clickWidth": 1.5,
     "crackOn": 1,
     "crackSens": 50,
     "noiseOn": 1,
     "noiseRed": 8,
     "noiseSmooth": 70
    }
   },
   {
    "name": "Old 78 rpm",
    "d": [
     "Shellac and very worn records: everything stronger",
     "Dischi a 78 giri e molto consumati: tutto più forte"
    ],
    "p": {
     "clickOn": 1,
     "clickSens": 70,
     "clickWidth": 2.5,
     "crackOn": 1,
     "crackSens": 70,
     "noiseOn": 1,
     "noiseRed": 16,
     "noiseThresh": 2,
     "noiseSmooth": 80
    }
   },
   {
    "name": "Cassette hiss",
    "d": [
     "Tape hiss without dulling the highs",
     "Fruscio del nastro senza spegnere gli acuti"
    ],
    "p": {
     "noiseOn": 1,
     "noiseRed": 12,
     "noiseSmooth": 75
    }
   }
  ]
 },
 {
  "name": [
   "Repair",
   "Riparazione"
  ],
  "items": [
   {
    "fc": true,
    "name": "Mains hum 50 Hz",
    "d": [
     "Europe: hum and its harmonics",
     "Europa: ronzio e le sue armoniche"
    ],
    "p": {
     "humOn": 1,
     "humFreq": 50,
     "humHarm": 12
    }
   },
   {
    "name": "Mains hum 60 Hz",
    "d": [
     "Americas and Japan: hum and its harmonics",
     "Americhe e Giappone: ronzio e le sue armoniche"
    ],
    "p": {
     "humOn": 1,
     "humFreq": 60,
     "humHarm": 12
    }
   },
   {
    "fc": true,
    "name": "Clipped recording",
    "d": [
     "Rebuilds the flattened peaks (output 2 dB lower to make room)",
     "Ricostruisce le creste schiacciate (uscita 2 dB più bassa per fargli posto)"
    ],
    "p": {
     "clipOn": 1,
     "clipLevel": -0.3,
     "output": -2
    }
   }
  ]
 }
];
