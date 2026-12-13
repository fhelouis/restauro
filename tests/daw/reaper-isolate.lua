-- FCP RESTAURO: come reaper-intrack.lua ma con voce e musica insieme (VOICE ISOLATE nello SPECTRUM del plugin).
-- Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
_G.RESTAURO_SRC = dir .. "/../../build/prove/iso/alice-musica-mix.wav"
dofile(dir .. "/reaper-intrack.lua")
