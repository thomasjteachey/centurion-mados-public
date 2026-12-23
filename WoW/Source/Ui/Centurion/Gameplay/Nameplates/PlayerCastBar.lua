local appearance = CenturionNameplateAppearance
CenturionNameplateAppearance = nil
local Atlas, SetAtlas = appearance.Atlas, appearance.SetAtlas
local Edges, SetFill, SetShown = appearance.Edges, appearance.SetFill, appearance.SetShown

local source = CastingBarFrame
local sourceText = CastingBarFrameText
if not source or not sourceText then return end

-- A separate display frame lets the timed Forever fade finish even when the
-- stock bar has already hidden itself after its frame-by-frame fade.
local view = CreateFrame("Frame", nil, UIParent)
view:Hide()
view:SetFrameStrata("HIGH")
view:EnableMouse(false)

-- PlayerCastingBarFrame in Forever 1.60.1.71542 uses the PC layout,
-- with the spell icon and cast time hidden by default.
local caption = Atlas(view, "BACKGROUND", "castTextBox")
Edges(caption, view, 0, 0, 0, -12)
local interruptGlow = Atlas(view, "BORDER", "interruptGlow")
interruptGlow:SetSize(222, 25)
interruptGlow:SetPoint("CENTER", view)
interruptGlow:SetBlendMode("ADD")
interruptGlow:SetAlpha(0)

-- Separate the track and caption into frame levels. Mados sorts textures
-- within a draw layer, so relying on creation order can put the caption on top.
local foreground = CreateFrame("Frame", nil, view)
foreground:SetAllPoints(view)
foreground:SetFrameLevel(view:GetFrameLevel() + 1)
local track = Atlas(foreground, "BACKGROUND", "castTrack")
Edges(track, view, -1, 1, 1, -1)
local fill = Atlas(foreground, "BORDER", "cast")
fill:SetPoint("TOPLEFT", view)
fill:SetPoint("BOTTOMLEFT", view)

local function Effect(key, mode)
    local texture = Atlas(foreground, "ARTWORK", key)
    texture:SetBlendMode(mode)
    texture:Hide()
    return texture
end

local energy = Effect("castEnergy", "ADD")
local frame = Atlas(foreground, "ARTWORK", "castBorder")
Edges(frame, view, -2, 2, 2, -2)
local flakes1 = Effect("castFlakes1", "ADD")
local flakes2 = Effect("castFlakes2", "ADD")
local flakes3 = Effect("castFlakes3", "ADD")
local channelGlow = Effect("channelGlow", "ADD")
local channelWisp = Effect("channelWisp", "ADD")
local channelSparkles1 = Effect("channelSparkles1", "BLEND")
local channelSparkles2 = Effect("channelSparkles2", "BLEND")
local flash = Atlas(foreground, "OVERLAY", "castFlash")
flash:SetBlendMode("ADD")
Edges(flash, view, -1, 1, 1, -1)

local text = foreground:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
text:SetSize(185, 16)
text:SetPoint("TOP", view, "TOP", 0, -10)
text:SetJustifyH("CENTER")

local spark = Atlas(foreground, "OVERLAY", "spark")
spark:SetSize(8, 20)
local shine = Atlas(foreground, "OVERLAY", "craftShine")
shine:SetBlendMode("ADD")
shine:Hide()
local glow = Atlas(foreground, "OVERLAY", "castPipGlow")

local castStyles = {
    cast = { full = "castFull", flash = "castFlash", glow = "castPipGlow", width = 37, height = 12, gap = 2, blend = "ADD" },
    crafting = { full = "craftingFull", flash = "craftingFlash", glow = "craftPipGlow", width = 37, height = 12, gap = 2, blend = "ADD" },
    channel = { full = "channelFull", flash = "channelFlash", glow = "channelShadow", width = 11, height = 11, gap = 3, blend = "BLEND" },
    unkickable = { full = "unkickable", flash = "castFlash" },
}
local finishEffects = {
    cast = { energy, flakes1, flakes2, flakes3 },
    crafting = { shine },
    channel = { channelGlow, channelWisp, channelSparkles1, channelSparkles2 },
}

local style = "cast"
local finishAt, failed, lastFraction
local activeFinishEffects
local shakeOffsets = { { -1, 1 }, { 0, -1 }, { 1, 1 }, { 0, 0 } }
local enabled = false

-- The Forever reference capture puts the 212-unit outer frame at 252 px
-- and its center 229.5 px above the bottom at 1440p.
local referenceScale = 0.635
local referenceBottom = 192.75

local function PositionView(shake)
    local rootScale = UIParent:GetEffectiveScale()
    local sourceScale = source:GetEffectiveScale() / rootScale
    local scale = referenceScale * sourceScale / rootScale
    if math.abs(view:GetScale() - scale) > 0.0001 then view:SetScale(scale) end

    local x, y = 0, 0
    if shake then x, y = unpack(shake) end
    if source.ignoreFramePositionManager or source:GetParent() ~= UIParent
        or (UnitHasVehicleUI and UnitHasVehicleUI("player")) then
        view:SetPoint("CENTER", source, "CENTER", x, y)
    else
        view:SetPoint("CENTER", UIParent, "BOTTOM", x, referenceBottom / sourceScale + y)
    end
end

-- Mados textures do not accept mask textures. Clip the original FX atlas
-- regions to the bar and adjust their UVs to keep the same size and motion.
local function PlaceEffect(texture, width, height, x, y, alpha, maskLeft, maskRight)
    local key = texture.atlasKey
    local left, right = x - width / 2, x + width / 2
    local bottom, top = y - height / 2, y + height / 2
    local halfWidth = math.min(view:GetWidth() / 2 + 1, 105)
    local halfHeight = math.min(view:GetHeight() / 2 + 1, 6.5)
    local x1, x2 = math.max(left, maskLeft or -halfWidth, -halfWidth), math.min(right, maskRight or halfWidth, halfWidth)
    local y1, y2 = math.max(bottom, -halfHeight), math.min(top, halfHeight)
    if x1 >= x2 or y1 >= y2 or alpha <= 0 then
        texture:Hide()
        return
    end
    texture:SetPoint("BOTTOMLEFT", view, "CENTER", x1, y1)
    texture:SetSize(x2 - x1, y2 - y1)
    SetAtlas(texture, key, (x2 - left) / width, (x1 - left) / width, (top - y2) / height, (top - y1) / height)
    texture:SetAlpha(alpha)
    texture:Show()
end

local function RenderFinishEffects(elapsed)
    local effects = elapsed and finishEffects[style] or nil
    if activeFinishEffects ~= effects then
        if activeFinishEffects then
            for _, texture in ipairs(activeFinishEffects) do texture:Hide() end
        end
        activeFinishEffects = effects
    end
    if not effects then return end

    local t = math.min(elapsed / 0.5, 1)
    if style == "cast" then
        local delayed = math.max(0, (t - 0.5) * 2)
        PlaceEffect(energy, 246.33, 124.44, 0, -100 + 220 * t, 1)
        PlaceEffect(flakes1, 109.5, 23, 0, -25 + 100 * t * t, 1)
        PlaceEffect(flakes2, 128, 37, 0, -45 + 90 * (2 - t) * t, 1)
        PlaceEffect(flakes3, 102.5, 17.5, 0, -25 + 25 * delayed * delayed, 1)
    elseif style == "crafting" then
        PlaceEffect(shine, 276, 119.5, 0, -110 + 180 * t, 1)
    elseif style == "channel" then
        local left = -view:GetWidth() / 2
        local glowAlpha = 0.5 * math.min(elapsed / 0.3, 1)
        local delayed = math.max(0, (elapsed - 0.1) / 0.5)
        local glowWidth = 21 * (1 + 3 * t)
        local wispMaskLeft = left - 90 + 50 * t
        PlaceEffect(channelGlow, glowWidth, 11, left + 10.5, 0, glowAlpha)
        PlaceEffect(channelWisp, 52, 16, left + 51, 0, 1, wispMaskLeft, wispMaskLeft + 54.5)
        PlaceEffect(channelSparkles1, 24, 7.5, left + 12 + 40 * t * t, 0, 1)
        PlaceEffect(channelSparkles2, 32.5, 8.5, left + 16.25 + 20 * delayed, 0, 1)
    end
end

local function Layout()
    if not enabled then return end

    local width, height = source:GetSize()
    if math.abs(width - 195) < 0.1 then width = 208 end
    if math.abs(height - 13) < 0.1 then height = 11 end
    view:SetSize(width, height)
end

local function Render()
    local visible = source:IsVisible()
    local active = visible and (source.casting or source.channeling)
    local now = GetTime()
    local fraction = appearance.RangeFraction(source)

    if active then
        local getSpell = source.channeling and UnitChannelInfo or UnitCastingInfo
        local _, _, _, _, _, _, craft, castIDOrShield, shield = getSpell(source.unit or "player")
        local uninterruptible = shield or (source.channeling and castIDOrShield)
        style = craft and "crafting" or uninterruptible and "unkickable" or source.channeling and "channel" or "cast"
        lastFraction, finishAt, failed = fraction, nil, nil
    elseif visible and not finishAt then
        -- The native cast bar can clear its animation flags to zero.
        if (source.fadeOut and source.fadeOut ~= 0) or (source.flash and source.flash ~= 0) then
            local r, g, b = source:GetStatusBarColor()
            finishAt = now
            failed = r > 0.95 and g < 0.05 and b < 0.05
        end
    end

    local elapsed = finishAt and (now - finishAt)
    local fadeDelay = failed and 1 or 0.2
    if (elapsed and elapsed >= fadeDelay + 0.3) or (not visible and not elapsed) then
        RenderFinishEffects()
        view:Hide()
        return
    end
    local alpha = elapsed and math.min(1, math.max(0, 1 - (elapsed - fadeDelay) / 0.3)) or source:GetAlpha()
    view:SetAlpha(alpha)
    PositionView(failed and shakeOffsets[math.floor((elapsed - 0.1) / 0.05) + 1])

    local width = view:GetWidth()
    local config = castStyles[style]
    local finished = elapsed and not failed
    local redSpark = failed and elapsed < 0.1
    if redSpark then
        fraction = lastFraction or fraction
    elseif elapsed then
        fraction = 1
    end
    SetFill(fill, failed and "playerInterrupted" or finished and config.full or style, width, fraction)
    if finished then
        SetAtlas(flash, config.flash)
        flash:SetAlpha(math.min(elapsed / 0.2, 1))
    end
    SetShown(flash, finished)
    RenderFinishEffects(finished and elapsed)

    local position = width * fraction
    SetAtlas(spark, redSpark and "interruptSpark" or "spark")
    spark:SetPoint("CENTER", view, "LEFT", position, 0)
    SetShown(spark, active or redSpark)
    if active and config.glow then
        SetAtlas(glow, config.glow)
        glow:SetBlendMode(config.blend)
        PlaceEffect(glow, config.width, config.height, position - width / 2 - config.gap - config.width / 2, 0, 1)
    else
        glow:Hide()
    end

    interruptGlow:SetAlpha(failed and math.max(0, 1 - elapsed) or 0)
    if visible then text:SetText(sourceText:GetText() or "") end
end

local function ShowView()
    if enabled and source:IsVisible() and not view:IsShown() then
        Layout()
        view:Show()
        Render()
    end
end

local function HideView()
    view:Hide()
    finishAt, failed, lastFraction = nil, nil, nil
    style = "cast"
    RenderFinishEffects()
end

local panel = CenturionOptionsPanel
local check = CreateFrame("CheckButton", "CenturionForeverPlayerCastBarCheck", panel, "InterfaceOptionsCheckButtonTemplate")
check:SetPoint("TOPLEFT", CenturionForeverNameplatesCheck or CenturionExpandedCharacterPaneCheck
    or CenturionIconSnapCheck, "BOTTOMLEFT", 0, -2)
CenturionForeverPlayerCastBarCheckText:SetText("WoW Forever player cast bar")
check.tooltipText = "Use the alternate cast bar for your character. Turn it off to restore Mados's default cast bar."

local nativeLayers = { "BACKGROUND", "BORDER", "ARTWORK", "OVERLAY" }
local function SetEnabled(on)
    check:SetChecked(on)
    if enabled == on then return end
    enabled = on
    if on then
        for _, layer in ipairs(nativeLayers) do source:DisableDrawLayer(layer) end
        ShowView()
    else
        HideView()
        for _, layer in ipairs(nativeLayers) do source:EnableDrawLayer(layer) end
    end
end

local function SavePreference(on)
    appearance.GetPreferences().playerCastBar = on
    SetEnabled(on)
end

check:SetScript("OnClick", function(self)
    local on = not not self:GetChecked()
    SavePreference(on)
    PlaySound(on and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
end)
appearance.TogglePlayerCastBar = function()
    SavePreference(not enabled)
    DEFAULT_CHAT_FRAME:AddMessage("WoW Forever player cast bar " .. (enabled and "enabled." or "disabled."))
end

view:SetScript("OnUpdate", Render)
source:HookScript("OnShow", ShowView)
source:HookScript("OnUpdate", function()
    -- Replay can start a new cast while the native bar is still fading.
    if source.casting or source.channeling then ShowView() end
end)
source:HookScript("OnHide", function()
    if not finishAt or source:GetAlpha() > (CASTING_BAR_ALPHA_STEP or 0.05) + 0.001 then
        HideView()
    end
end)
source:HookScript("OnSizeChanged", Layout)

local login = CreateFrame("Frame")
login:RegisterEvent("PLAYER_LOGIN")
login:SetScript("OnEvent", function(self)
    SetEnabled(appearance.GetPreferences().playerCastBar ~= false)
    self:UnregisterEvent("PLAYER_LOGIN")
end)
