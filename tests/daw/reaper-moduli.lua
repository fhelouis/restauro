-- FCP RESTAURO: i 14 moduli staccati in REAPER, VST3 e AU: si caricano? elaborano? REAPER compensa la loro latenza?
-- Renderizza out/sporca.wav con ogni modulo in out/mod-<formato>-<n>.wav, poi tests/daw/confronta-moduli.py.
-- Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
local out = dir .. "/out"
local log = io.open(out .. "/moduli-log.txt", "w")
local function L(s) log:write(s .. "\n"); log:flush() end
local M = {"Clipping","Clicks","Crackle","Hum","Plosives","Noise","Less Room","Breaths","Esses","Mouth Noise","Tone","Steady Level","Pauses","Wind"}
for _, kind in ipairs({"VST3", "AU"}) do
  for i, name in ipairs(M) do
    reaper.InsertTrackAtIndex(0, true)
    local tr = reaper.GetTrack(0, 0)
    reaper.SetOnlyTrackSelected(tr)
    reaper.SetEditCurPos(0, false, false)
    reaper.InsertMedia(out .. "/sporca.wav", 0)
    local fx = reaper.TrackFX_AddByName(tr, kind .. ":FCP RESTAURO " .. name .. " (FCP Plugins)", false, -1)
    local _, got = reaper.TrackFX_GetFXName(tr, fx, "")
    local _, pdc = reaper.TrackFX_GetNamedConfigParm(tr, fx, "pdc")
    L(table.concat({kind, i, name, "fx=" .. fx, "nome=" .. tostring(got), "parametri=" .. reaper.TrackFX_GetNumParams(tr, fx), "pdc=" .. tostring(pdc)}, " | "))
    if fx >= 0 then
      reaper.GetSetProjectInfo_String(0, "RENDER_FILE", out, true)
      reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", "mod-" .. kind:lower() .. "-" .. i, true)
      reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)
      reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
      reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 1, true)
      reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true)
      reaper.Main_OnCommand(41824, 0)
    end
    reaper.DeleteTrack(tr)
  end
end
L("fine")
log:close()
reaper.Main_SaveProjectEx(0, out .. "/prova.rpp", 0)
reaper.Main_OnCommand(40004, 0)
