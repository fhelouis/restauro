-- FCP RESTAURO: DE-BLEED fra due tracce in REAPER. Traccia 1: voce col rientro della musica; traccia 2: la musica. Un
-- RESTAURO per traccia: CAPTURE su tutti e due, poi Bleed sulla prima. Con out/render-ora fa il render della traccia 1.
-- Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
local src = dir .. "/../../build/prove/rientro-daw/"
reaper.InsertTrackAtIndex(0, true)
local t2 = reaper.GetTrack(0, 0)
reaper.SetOnlyTrackSelected(t2)
reaper.SetEditCurPos(0, false, false)
reaper.InsertMedia(src .. "musica.wav", 0)
reaper.SetMediaItemInfo_Value(reaper.GetTrackMediaItem(t2, 0), "D_POSITION", 2)
reaper.TrackFX_Show(t2, reaper.TrackFX_AddByName(t2, "VST3:FCP RESTAURO (FCP Plugins)", false, -1), 3)
reaper.SetEditCurPos(0, false, false)
_G.RESTAURO_SRC = src .. "microfono.wav"
dofile(dir .. "/reaper-intrack.lua")
