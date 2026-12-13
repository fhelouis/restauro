-- FCP RESTAURO: apre in REAPER una traccia stereo e una 5.1 con RESTAURO (VST3 e AU) e mostra le finestre del plugin.
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
local src = dir .. "/../../ascolto/confronto/pink_wide.wav"
reaper.InsertTrackAtIndex(0, true)
local tr = reaper.GetTrack(0, 0)
reaper.SetOnlyTrackSelected(tr)
reaper.InsertMedia(src, 0)
local a = reaper.TrackFX_AddByName(tr, "VST3:FCP RESTAURO (FCP Plugins)", false, -1)
reaper.TrackFX_Show(tr, a, 3)
reaper.InsertTrackAtIndex(1, true)
local t2 = reaper.GetTrack(0, 1)
reaper.SetMediaTrackInfo_Value(t2, "I_NCHAN", 6)
local b = reaper.TrackFX_AddByName(t2, "AU:FCP RESTAURO (FCP Plugins)", false, -1)
reaper.TrackFX_Show(t2, b, 3)
