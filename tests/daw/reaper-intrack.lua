-- FCP RESTAURO: prova di CAPTURE e IN TRACK in REAPER. Apre la traccia col plugin e il master muto; quando compare
-- out/render-ora fa il render del progetto (out/intrack.wav), lo salva, lo riapre e lo rirende (out/intrack-riaperto.wav).
-- Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
local out = dir .. "/out"
os.remove(out .. "/render-ora")
reaper.InsertTrackAtIndex(0, true)
local tr = reaper.GetTrack(0, 0)
reaper.SetOnlyTrackSelected(tr)
reaper.InsertMedia(_G.RESTAURO_SRC or (out .. "/sporca.wav"), 0)
reaper.SetMediaItemInfo_Value(reaper.GetTrackMediaItem(tr, 0), "D_POSITION", 2)  -- non dall'inizio: deve contare la posizione
reaper.TrackFX_Show(tr, reaper.TrackFX_AddByName(tr, (_G.RESTAURO_KIND or "VST3") .. ":FCP RESTAURO (FCP Plugins)", false, -1), 3)
local master = reaper.GetMasterTrack(0)
reaper.SetMediaTrackInfo_Value(master, "B_MUTE", 1)
reaper.SetEditCurPos(1, true, false)
local function render(name)
  reaper.SetMediaTrackInfo_Value(reaper.GetMasterTrack(0), "B_MUTE", 0)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", out, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)
  reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
  reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 1, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true)
  reaper.Main_OnCommand(41824, 0)
end
local function wait()
  local f = io.open(out .. "/render-ora", "r")
  if not f then reaper.defer(wait) return end
  f:close(); os.remove(out .. "/render-ora")
  reaper.OnStopButton()
  render("intrack")
  reaper.Main_SaveProjectEx(0, out .. "/intrack.rpp", 0)
  reaper.Main_openProject("noprompt:" .. out .. "/intrack.rpp")
  render("intrack-riaperto")
  reaper.Main_SaveProjectEx(0, out .. "/intrack.rpp", 0)
  local g = io.open(out .. "/render-fatto", "w"); g:write("ok"); g:close()
  reaper.Main_OnCommand(40004, 0)
end
reaper.defer(wait)
