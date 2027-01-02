#pragma once

namespace CenturionClient {
inline constexpr const char* VideoOptionsScript = R"lua(
local frame, effects = VideoOptionsFrame, VideoOptionsEffectsPanel
local triple = VideoOptionsResolutionPanelTripleBuffer
local defaults = VideoOptionsFrameDefaults or VideoOptionsFrameDefault
local login = frame and frame:GetParent() == GlueParent
if not frame or not effects or not triple or not defaults
    or not GetMadosVideoRecommendation or VideoOptionsFrameAutoDetect then return end

local button = CreateFrame("Button", "VideoOptionsFrameAutoDetect", frame,
    login and "GlueButtonSmallTemplateBlue" or "UIPanelButtonTemplate")
button:SetSize(login and 126 or 132, login and 38 or 22)
button:SetPoint("LEFT", defaults, "RIGHT", login and 0 or 6, 0)
button:SetText("Auto Detect")
local result = button:CreateFontString(nil, "OVERLAY", login and "GlueFontNormalSmall" or "GameFontNormalSmall")
result:SetPoint("LEFT", button, "RIGHT", login and 0 or 8, 0)

-- The glue API throws for missing renderer CVars. In game it returns nil.
local function Read(name)
    local ok, value = pcall(GetCVar, name)
    if ok then return tonumber(value) end
end

local pending, edits, sliders = {}, {}, {}
-- Claude RAIDGFX: the Lighting and Distance page shows either the base settings (prefix "") or their raid and battleground
-- twins (prefix "RAID", CenturionGraphicsProfile). locked greys the page while that second set is turned off.
local prefix, locked = "", false
local capping = false -- Claude AUTOCAP
local function Refresh()
    for _, slider in ipairs(sliders) do slider:Refresh() end
end
local function ClearPreview()
    pending = {}
    result:SetText("")
end
local function Discard()
    edits = {}
    ClearPreview()
end
local function Commit(values)
    for name, value in pairs(values) do
        if Read(name) ~= nil then SetCVar(name, value) end
    end
end

button:SetScript("OnClick", function()
    local quality, hd = GetMadosVideoRecommendation()
    if not quality then
        result:SetText("Unavailable")
        return
    end
    PlaySound("igMainMenuOption")
    -- Claude AUTOHD: hd carries this level's Lighting and Distance quality sliders. The sliders it leaves out are strengths
    -- (looks, not speed): Auto Detect puts those back to their defaults, so the result never depends on old edits.
    for _, slider in ipairs(sliders) do
        for _, name in ipairs({slider.key, slider.toggle}) do
            if hd[name] == nil and Read(name) ~= nil then
                local ok, value = pcall(GetCVarDefault, name)
                if ok and value then hd[name] = value end
            end
        end
    end
    VideoOptionsEffectsPanel_SetVideoQuality(quality)
    triple:SetChecked(true)
    BlizzardOptionsPanel_CheckButton_SetNewValue(triple)
    pending = hd
    -- Auto Detect owns only the keys it recommends. Keep other manual edits.
    for name in pairs(hd) do edits[name] = nil end
    -- Claude AUTOCAP: hd also carries the caps on stock settings (farclip, extShadowQuality). Show them on the stock
    -- sliders; moving one of those sliders afterwards drops the cap, so a player's own choice wins.
    capping = true
    for _, control in ipairs(effects.controls or {}) do
        local value = control.cvar and hd[control.cvar]
        if value and control.GetMinMaxValues and control.SetValue then
            local low, high = control:GetMinMaxValues()
            value = tonumber(value)
            if value and low and high and value >= low and value <= high then control:SetValue(value) end
        end
        if control.cvar and not control.autoCapHooked and control.HookScript and control.GetMinMaxValues then
            control.autoCapHooked = true
            control:HookScript("OnValueChanged", function(self)
                if capping then return end
                pending[self.cvar] = nil
                -- Claude AUTOHD: the HD draw distance cap goes with the view distance cap.
                if self.cvar == "farclip" and pending.hdCataViewFar then
                    pending.hdCataViewFar = nil
                    Refresh()
                end
            end)
        end
    end
    capping = false
    Refresh()
    result:SetText(_G["VIDEO_QUALITY_LABEL"..quality] or tostring(quality))
    VideoOptionsFrameApply:Enable()
end)

-- Use the same panel callbacks on the login screen and in the world.
-- Stock controls own their own pending values and graphics restart flags.
local okay, default = effects.okay, effects.default
effects.okay = function(self)
    okay(self)
    Commit(pending)
    ClearPreview()
end
effects.default = function(self)
    ClearPreview()
    default(self)
    Refresh()
end
frame:HookScript("OnHide", Discard)

if not frame.panelContainer or not OptionsFrame_AddCategory then return end
local panel = CreateFrame("Frame", "VideoOptionsMadosPanel", frame.panelContainer)
panel:Hide()
panel.name = "Lighting and Distance"
local title = panel:CreateFontString(nil, "ARTWORK", login and "OptionsFontLarge" or "GameFontNormalLarge")
title:SetPoint("TOPLEFT", 16, -16)
title:SetText(panel.name)
local note = panel:CreateFontString(nil, "ARTWORK", login and "OptionsFontHighlightSmall" or "GameFontHighlightSmall")
note:SetPoint("TOPLEFT", 16, -42)
note:SetWidth(380)
note:SetJustifyH("LEFT")
note:SetText("Lower Effects presets can limit these settings. Your choices are saved when you click Apply or OK.")

local function Preview(name)
    -- Auto Detect's preview (pending) belongs to the base settings.
    return tonumber(edits[prefix..name] or (prefix == "" and pending[name] or nil)) or Read(prefix..name)
end
local function Stage(name, value)
    if prefix == "" then pending[name] = nil end
    edits[prefix..name] = tostring(value)
end

-- Positions are integers, including percentages. This avoids rounding errors
-- in the native slider and keeps integer-only CVars free of decimal suffixes.
local function AddSlider(column, row, label, key, spec, tip)
    local name = "VideoOptionsMadosPanel"..key
    local slider = CreateFrame("Slider", name, panel, "OptionsSliderTemplate")
    sliders[#sliders + 1] = slider
    slider.key, slider.toggle = key, spec.toggle
    slider.tooltipText = tip
    slider:SetPoint("TOPLEFT", 18 + column * 200, -88 - row * 38)
    slider:SetWidth(177)
    -- Quality zero is a real level. Strength sliders use zero for Off.
    local minimum = spec.toggle and spec.levels and -1 or 0
    slider:SetMinMaxValues(minimum, spec.max or #(spec.levels or spec.values) - 1)
    slider:SetValueStep(spec.step or 1)
    local caption, value = _G[name.."Text"], _G[name.."High"]
    _G[name.."Low"]:Hide()
    caption:ClearAllPoints()
    caption:SetPoint("BOTTOMLEFT", slider, "TOPLEFT", 0, 1)
    caption:SetText(label)
    value:ClearAllPoints()
    value:SetPoint("BOTTOMRIGHT", slider, "TOPRIGHT", 0, 1)
    value:SetTextColor(1, .82, 0)

    local function Display(pos, raw)
        if spec.levels then return spec.levels[pos + 1] end
        if spec.percent then return math.floor(raw * 100 + .5).."%" end
        if spec.values then return raw == 0 and "Preset" or raw.." yd" end
        return tostring(raw)
    end
    slider:SetScript("OnValueChanged", function(self, pos)
        if self.loading then return end
        local off = spec.toggle and pos == minimum
        if spec.toggle then Stage(spec.toggle, off and 0 or 1) end
        if off then
            -- Dragging through lower levels to Off must preserve the saved level.
            edits[prefix..key] = nil
            value:SetText(spec.off or "Off")
        else
            local raw = spec.values and spec.values[pos + 1] or pos
            if spec.percent then raw = raw / 100 end
            Stage(key, raw)
            value:SetText(Display(pos, raw))
        end
        VideoOptionsFrameApply:Enable()
    end)
    function slider:Refresh()
        local raw = Preview(key)
        local enabled = spec.toggle and Preview(spec.toggle)
        if not raw or (spec.toggle and not enabled) then
            self:Disable()
            self:SetAlpha(.5)
            value:SetText("N/A")
            return
        end
        if locked then
            self:Disable()
            self:SetAlpha(.5)
        else
            self:Enable()
            self:SetAlpha(1)
        end
        local pos = spec.percent and raw * 100 or raw
        if spec.values then
            pos = 0
            for i, candidate in ipairs(spec.values) do
                if math.abs(candidate - raw) < math.abs(spec.values[pos + 1] - raw) then pos = i - 1 end
            end
        end
        self.loading = true
        self:SetValue(enabled == 0 and minimum or pos)
        self.loading = nil
        -- A saved console value can fall between the slider stops.
        value:SetText(enabled == 0 and (spec.off or "Off") or Display(self:GetValue(), raw))
    end
end

local distance = {levels = {"Normal", "High", "Extreme"}}
AddSlider(0, 0, "HD view", "hdCataViewQuality",
    {toggle = "hdCataViewDistance", levels = {"Low", "Fair", "Good", "High", "Ultra"}},
    "Sets terrain and horizon detail. Off uses the view distance from Effects.")
AddSlider(0, 1, "Draw distance", "hdCataViewFar",
    {values = {0, 185, 250, 375, 507, 625, 727, 875, 1000, 1057, 1125, 1250, 1375, 1500, 1583}},
    "Overrides the HD view distance in yards. Preset follows HD view quality. Low and some maps limit the range.")
AddSlider(0, 2, "Object distance", "hdObjDist", distance, "Keeps smaller scenery visible farther away.")
AddSlider(0, 3, "Light distance", "hdLitObjDist", distance, "Keeps lamps and lanterns lit farther away.")
AddSlider(0, 4, "Lighting quality", "hdLvQuality",
    {values = {3, 2, 1}, levels = {"Low", "Medium", "High"}},
    "Sets the quality of dynamic lights. Requires Good or higher Effects.")
AddSlider(0, 5, "Point lights", "hdPointLightStrength",
    {toggle = "hdPointLights", percent = true, max = 200, step = 5},
    "Controls how brightly torches, fires, lamps and spells light nearby surfaces and characters. Off keeps your lamp and spell settings.")
AddSlider(0, 6, "Dynamic lamps", "hdLvLampCount",
    {toggle = "hdLvLamps", max = 256, step = 8},
    "Limits the number of dynamic lamps. Good allows 32 and High allows 64.")
AddSlider(0, 7, "Spell lighting", "hdLvSpellGain",
    {toggle = "hdLvSpells", percent = true, max = 400, step = 10},
    "Controls the brightness of light cast by spells. Requires Good or higher Effects.")
AddSlider(0, 8, "Forever fog", "hdFogDensity",
    {percent = true, max = 500, step = 10},
    "100% follows the zone, time of day and weather. Set to 0% to keep only distance fog. Low Effects disables volumetric fog.")

AddSlider(1, 0, "Ambient occlusion", "hdAOQuality",
    {toggle = "hdAO", levels = {"Low", "Medium", "High", "Ultra"}},
    "Adds shading where surfaces meet. Low Effects disables this effect.")
AddSlider(1, 1, "Occlusion strength", "hdAOStrength",
    {percent = true, max = 300, step = 5}, "Adjusts the darkness of ambient occlusion.")
AddSlider(1, 2, "Sun shadows", "hdSunQuality",
    {toggle = "hdSunShadows", levels = {"Low", "High"}},
    "Softens sun shadow edges. Requires Good or higher Effects.")
AddSlider(1, 3, "Shadow strength", "hdSunStrength",
    {percent = true, max = 100, step = 5}, "Adjusts the darkness of HD sun shadows.")
AddSlider(1, 4, "Contact shadows", "hdSunContactStrength",
    {toggle = "hdSunContact", percent = true, max = 100, step = 5},
    "Adds fine shadows beneath objects. Requires sun shadows and High or higher Effects.")
AddSlider(1, 5, "Bloom", "hdBloomStrength",
    {toggle = "hdBloom", percent = true, max = 500, step = 10},
    "Adds a glow around bright areas. Low Effects disables bloom.")
AddSlider(1, 6, "Sun rays", "hdRaysStrength",
    {toggle = "hdRays", percent = true, max = 500, step = 10},
    "Adjusts the brightness of rays from the sun. Requires Good or higher Effects.")
AddSlider(1, 7, "Color grading", "hdGradeStrength",
    {percent = true, max = 200, step = 5}, "Adjusts the strength of each zone's color palette.")
AddSlider(1, 8, "Particle quality", "hdParticles",
    {levels = {"Classic", "Soft", "Lit", "Full"}},
    "Soft blends smoke, fire and spells into the world and smooths their animation. Lit lets nearby lights color smoke and dust. Full adds rising heat over fire spells. Low and Fair Effects stop at Soft.")

-- Claude RAIDGFX: CenturionGraphicsOptions switches the page between the two sets.
panel.sliders = sliders
function panel:SetProfile(newPrefix, isLocked)
    prefix, locked = newPrefix or "", isLocked and true or false
    Refresh()
end
panel.refresh = Refresh
panel.cancel = Discard
panel.okay = function()
    Commit(edits)
    edits = {}
    Refresh()
end
panel.default = function()
    -- Like the stock panels, this runs only after confirming Defaults.
    Discard()
    local function Reset(name)
        if name and Read(name) ~= nil then
            local value = GetCVarDefault(name)
            if value then SetCVar(name, value) end
        end
    end
    for _, slider in ipairs(sliders) do
        Reset(slider.key)
        Reset(slider.toggle)
    end
end
OptionsFrame_AddCategory(frame, panel)
)lua"  // two literals: the compiler takes 16 KB at most in one
R"lua(
-- Claude HDR: a page of its own. A brightness can only be chosen by looking at it, so these apply at once and Cancel
-- puts them back.
if not GetHDRStatus then return end
local hdr = CreateFrame("Frame", "VideoOptionsHDRPanel", frame.panelContainer)
hdr:Hide()
hdr.name = "HDR"
title = hdr:CreateFontString(nil, "ARTWORK", login and "OptionsFontLarge" or "GameFontNormalLarge")
title:SetPoint("TOPLEFT", 16, -16)
title:SetText(hdr.name)
local about = hdr:CreateFontString(nil, "ARTWORK", login and "OptionsFontHighlightSmall" or "GameFontHighlightSmall")
about:SetPoint("TOPLEFT", 16, -42)
about:SetWidth(380)
about:SetJustifyH("LEFT")
about:SetText("Shows the sun, fire and spells brighter than white. Needs an HDR monitor with HDR turned on in the Windows display settings.")
local status = hdr:CreateFontString(nil, "ARTWORK", login and "OptionsFontSmall" or "GameFontNormalSmall")
status:SetPoint("TOPLEFT", 16, -84)
status:SetWidth(380)
status:SetJustifyH("LEFT")

local before, rows = {}, {}
-- No HDR on this monitor (or card): the HDR rows read Off and are greyed out, whatever is saved for another monitor.
local possible
local function Possible()
    local _, on, can = GetHDRStatus()
    return (on or can) and true or false
end
local function Show()
    possible = Possible()
    for _, row in ipairs(rows) do row:Refresh() end
end
local function AddRow(row, label, key, spec, tip)
    local name = "VideoOptionsHDRPanel"..key
    local slider = CreateFrame("Slider", name, hdr, "OptionsSliderTemplate")
    rows[#rows + 1] = slider
    slider.tooltipText = tip
    slider:SetPoint("TOPLEFT", 18, -136 - row * 44)
    slider:SetWidth(300)
    slider:SetMinMaxValues(0, #spec.values - 1)
    slider:SetValueStep(1)
    local caption, value = _G[name.."Text"], _G[name.."High"]
    _G[name.."Low"]:Hide()
    caption:ClearAllPoints()
    caption:SetPoint("BOTTOMLEFT", slider, "TOPLEFT", 0, 1)
    caption:SetText(label)
    value:ClearAllPoints()
    value:SetPoint("BOTTOMRIGHT", slider, "TOPRIGHT", 0, 1)
    value:SetTextColor(1, .82, 0)
    slider:SetScript("OnValueChanged", function(self, pos)
        pos = math.floor(pos + .5)
        value:SetText(spec.text(spec.values[pos + 1]))
        if self.loading then return end
        if before[key] == nil then before[key] = GetCVar(key) end
        SetCVar(key, spec.values[pos + 1])
        VideoOptionsFrameApply:Enable()
    end)
    function slider:Refresh()
        local raw, pos = Read(key), 1
        if not raw then self:Disable() value:SetText("N/A") return end
        local usable = possible or not spec.hdr
        if usable then self:Enable() else self:Disable() end
        self:SetAlpha(usable and 1 or .5)
        if not usable then
            self.loading = true
            self:SetValue(0)
            self.loading = nil
            value:SetText(key == "hdHDR" and "Off" or "N/A")
            return
        end
        for i, candidate in ipairs(spec.values) do
            if math.abs(candidate - raw) < math.abs(spec.values[pos] - raw) then pos = i end
        end
        self.loading = true
        self:SetValue(pos - 1)
        self.loading = nil
        value:SetText(spec.text(raw))
    end
end
local function Steps(first, from, to, step)
    local out = {first}
    for v = from, to, step do out[#out + 1] = v end
    return out
end
AddRow(0, "HDR picture", "hdHDR",
    {hdr = true, values = {0, 1}, text = function(v) return v == 0 and "Off" or "On" end},
    "On: used whenever Windows runs this monitor in HDR. Any other monitor keeps the normal picture.")
AddRow(1, "Interface brightness", "hdHDRInterface",
    {hdr = true, values = Steps(0, 80, 500, 10), text = function(v) return v == 0 and "As Windows" or v.." nits" end},
    "How bright the white of text, buttons and windows is in HDR. As Windows follows the SDR brightness in the Windows HDR settings.")
AddRow(2, "World brightness", "hdHDRWorldBrightness",
    {hdr = true, values = {.5, .6, .7, .8, .9, 1, 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7, 1.8, 1.9, 2}, text = function(v) return math.floor(v * 100 + .5).."%" end},
    "How bright the world is next to the interface in HDR.")
AddRow(3, "Brightest light", "hdHDRPeak",
    {hdr = true, values = Steps(0, 300, 2000, 100), text = function(v) return v == 0 and "As the monitor" or v.." nits" end},
    "The brightest the sun and spells get in HDR. As the monitor uses what the monitor reports.")
AddRow(4, "High precision world", "hdHDRWorld",
    {values = {0, 1}, text = function(v) return v == 0 and "Off" or "On" end},
    "Keeps the color in very bright light on every monitor. HDR needs it. Turn it off on a slow graphics card.")
local wait = 0
hdr:SetScript("OnUpdate", function(self, elapsed)
    wait = wait - elapsed
    if wait <= 0 then wait = .5 status:SetText((GetHDRStatus())) if Possible() ~= possible then Show() end end
end)
hdr:SetScript("OnShow", function() wait = 0 end)
hdr.refresh = Show
hdr.okay = function() before = {} end
hdr.cancel = function()
    for key, value in pairs(before) do SetCVar(key, value) end
    before = {}
    Show()
end
hdr.default = function()
    before = {}
    for _, key in ipairs({"hdHDR", "hdHDRInterface", "hdHDRWorldBrightness", "hdHDRPeak", "hdHDRWorld"}) do
        local value = Read(key) and GetCVarDefault(key)
        if value then SetCVar(key, value) end
    end
    Show()
end
OptionsFrame_AddCategory(frame, hdr)
)lua";
}
