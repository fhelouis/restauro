-- FCP RESTAURO: in REAPER la voce rovinata con RESTAURO (per CAPTURE e IN TRACK) e quattro moduli staccati, finestre aperte.
-- Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
reaper.InsertTrackAtIndex(0, true)
local tr = reaper.GetTrack(0, 0)
reaper.SetOnlyTrackSelected(tr)
reaper.InsertMedia(dir .. "/out/sporca.wav", 0)
reaper.TrackFX_Show(tr, reaper.TrackFX_AddByName(tr, "VST3:FCP RESTAURO (FCP Plugins)", false, -1), 3)
reaper.InsertTrackAtIndex(1, true)
local t2 = reaper.GetTrack(0, 1)
reaper.SetOnlyTrackSelected(t2)
reaper.SetEditCurPos(0, false, false)
reaper.InsertMedia(dir .. "/out/sporca.wav", 0)
reaper.SetMediaTrackInfo_Value(t2, "B_MUTE", 1)
for _, n in ipairs({"VST3:FCP RESTAURO Noise", "AU:FCP RESTAURO Hum", "VST3:FCP RESTAURO Steady Level", "AU:FCP RESTAURO Clicks"}) do
  reaper.TrackFX_Show(t2, reaper.TrackFX_AddByName(t2, n .. " (FCP Plugins)", false, -1), 3)
end
reaper.SetEditCurPos(0, true, false)
