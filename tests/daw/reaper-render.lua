-- FCP RESTAURO: prova in REAPER. Mette il plugin (VST3 e poi AU) sulla voce rovinata (out/sporca.wav, da sporca.py),
-- accende DE-CLICK, DE-HUM, DE-NOISE, MOUTH, TONE, LEVEL e PAUSES, renderizza in WAV 32 bit float e chiude REAPER.
-- Uso: REAPER -newinst -nosplash -new tests/daw/reaper-render.lua
-- Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
local dir = ({reaper.get_action_context()})[2]:match("^(.*)/")
local out = dir .. "/out"
local src = out .. "/sporca.wav"
local log = io.open(out .. "/reaper-log.txt", "w")
local function L(s) log:write(s .. "\n"); log:flush() end
local want = { ["Clicks"] = 1, ["Hum"] = 1, ["Noise"] = 1, ["Mouth Noise"] = 1, ["Tone"] = 1, ["Level"] = 1, ["Pauses"] = 1 }
local function run(kind, fxname, file)
  reaper.InsertTrackAtIndex(0, true)
  local tr = reaper.GetTrack(0, 0)
  reaper.SetOnlyTrackSelected(tr)
  reaper.SetEditCurPos(0, false, false)
  reaper.InsertMedia(src, 0)
  local fx = reaper.TrackFX_AddByName(tr, fxname, false, -1)
  L(kind .. " fx=" .. fx)
  if fx < 0 then reaper.DeleteTrack(tr); return end
  local n = reaper.TrackFX_GetNumParams(tr, fx)
  L(kind .. " parametri=" .. n)
  local set = 0
  for i = 0, n - 1 do
    local _, name = reaper.TrackFX_GetParamName(tr, fx, i, "")
    local v = want[name]
    if v then
      reaper.TrackFX_SetParamNormalized(tr, fx, i, v)
      local _, txt = reaper.TrackFX_GetFormattedParamValue(tr, fx, i, "")
      L(kind .. " " .. name .. " = " .. txt)
      set = set + 1
    end
  end
  L(kind .. " comandi impostati=" .. set)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", out, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", file, true)
  reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)
  reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
  reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 1, true) -- progetto intero
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdyAAAQ==", true) -- WAV 32 bit float
  reaper.Main_OnCommand(41824, 0) -- render con le impostazioni del progetto
  L(kind .. " render fatto")
  reaper.DeleteTrack(tr)
end
run("VST3", "VST3:FCP RESTAURO (FCP Plugins)", "reaper-vst3")
run("AU", "AU:FCP RESTAURO (FCP Plugins)", "reaper-au")
L("fine")
log:close()
reaper.Main_SaveProjectEx(0, out .. "/prova.rpp", 0) -- salvato: REAPER esce senza chiedere
reaper.Main_OnCommand(40004, 0) -- esce
