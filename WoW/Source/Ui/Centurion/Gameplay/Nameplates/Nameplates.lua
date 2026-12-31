local appearance = {}
CenturionNameplateAppearance = appearance

local textures = {
    ["interface\\targetingframe\\ui-targetingframe-flash"] = "threat",
    ["interface\\targetingframe\\ui-targetingframe-skull"] = "skull",
    ["interface\\targetingframe\\ui-raidtargetingicons"] = "raidMark",
    ["interface\\tooltips\\nameplate-glow"] = "hover",
    ["interface\\tooltips\\nameplate-castbar-shield"] = "castShield",
    ["interface\\tooltips\\elitenameplateicon"] = "elite",
}

local function SetShown(region, shown)
    if shown then
        region:Show()
    else
        region:Hide()
    end
end

local function ReadPlate(plate)
    if plate:GetName() then return end

    local source = {}
    for _, region in ipairs({ plate:GetRegions() }) do
        if region:IsObjectType("Texture") then
            local path = region:GetTexture()
            local key = path and textures[path:lower():gsub("/", "\\"):gsub("%.blp$", "")]
            if key then
                source[key] = region
            elseif region:GetDrawLayer() == "OVERLAY" then
                source.castIcon = region
            end
        elseif region:IsObjectType("FontString") then
            local point = region:GetPoint(1)
            if point == "BOTTOM" then
                source.name = region
            elseif point == "CENTER" then
                source.level = region
            end
        end
    end

    -- Mados creates the two native bars in health, cast order. The unique
    -- plate regions keep other anonymous children of WorldFrame out.
    if not (source.threat and source.hover and source.skull and source.raidMark
        and source.elite and source.castShield and source.castIcon and source.name and source.level) then
        return
    end
    local health, cast = plate:GetChildren()
    if not (health and health:IsObjectType("StatusBar") and cast and cast:IsObjectType("StatusBar")) then
        return
    end
    source.health = health
    source.cast = cast
    return source
end

local art = "Interface\\Centurion\\Nameplates\\Art\\"

-- Calibrate Mados WorldFrame units to the selected Forever plate at the
-- same framebuffer resolution. The bar is wider relative to its height.
local plateScale = 0.81
local verticalScale = 0.8

-- Forever 1.60.1.71542 atlas coordinates for the C60 artwork.
local atlas = {
    health       = { "Cooldown", 0.341796875, 0.826171875, 0.29296875, 0.37109375 },
    healthTrack  = { "Cooldown", 0.341796875, 0.857421875, 0.00390625, 0.15234375 },
    selected     = { "Cooldown", 0.341796875, 0.857421875, 0.16015625, 0.28515625 },
    auraBorder   = { "Cooldown", 0.001953125, 0.337890625, 0.00390625, 0.67578125 },
    level        = { "Level", 0.7578125, 0.9921875, 0.4296875, 0.6640625 },
    levelBorder  = { "Level", 0.0078125, 0.4453125, 0.4296875, 0.7734375 },
    skull        = { "Level", 0.0078125, 0.4140625, 0.0078125, 0.4140625 },
    castTrack    = { "Casting", 0.0009765625, 0.4130859375, 0.3671875, 0.41796875 },
    castBorder   = { "Casting", 0.412109375, 0.828125, 0.001953125, 0.060546875 },
    castTextBox  = { "Casting", 0.0009765625, 0.41015625, 0.001953125, 0.11328125 },
    cast         = { "Casting", 0.4111328125, 0.8193359375, 0.515625, 0.55859375 },
    channel      = { "Casting", 0.0009765625, 0.4091796875, 0.515625, 0.55859375 },
    crafting     = { "Casting", 0.4111328125, 0.8193359375, 0.46875, 0.51171875 },
    castFull     = { "Casting", 0.4189453125, 0.8330078125, 0.3046875, 0.359375 },
    channelFull  = { "Casting", 0.4189453125, 0.8349609375, 0.1171875, 0.17578125 },
    craftingFull = { "Casting", 0.0009765625, 0.4169921875, 0.1171875, 0.17578125 },
    castFlash    = { "Casting", 0.0009765625, 0.4169921875, 0.2421875, 0.30078125 },
    channelFlash = { "Casting", 0.4189453125, 0.8349609375, 0.1796875, 0.23828125 },
    craftingFlash = { "Casting", 0.0009765625, 0.4169921875, 0.1796875, 0.23828125 },
    unkickable   = { "Casting", 0.4111328125, 0.8193359375, 0.75, 0.79296875 },
    interrupted  = { "Casting", 0.4111328125, 0.8193359375, 0.65625, 0.69921875 },
    playerInterrupted = { "Casting", 0.0009765625, 0.4091796875, 0.65625, 0.69921875 },
    spark        = { "Casting", 0.076171875, 0.0859375, 0.796875, 0.9140625 },
    interruptSpark = { "CastingFX", 0.474609375, 0.484375, 0.66015625, 0.77734375 },
    castPipGlow  = { "CastingFX", 0.7939453125, 0.8662109375, 0.34375, 0.390625 },
    craftPipGlow = { "CastingFX", 0.8974609375, 0.9697265625, 0.27734375, 0.32421875 },
    channelShadow = { "CastingFX", 0.9775390625, 0.9990234375, 0.001953125, 0.044921875 },
    interruptGlow = { "CastingFX", 0.5419921875, 0.9755859375, 0.103515625, 0.201171875 },
    castEnergy    = { "CastingFX", 0.0009765625, 0.47265625, 0.47265625, 0.94921875 },
    castFlakes1   = { "CastingFX", 0.5419921875, 0.755859375, 0.353515625, 0.443359375 },
    castFlakes2   = { "CastingFX", 0.5419921875, 0.7919921875, 0.205078125, 0.349609375 },
    castFlakes3   = { "CastingFX", 0.7939453125, 0.994140625, 0.205078125, 0.2734375 },
    craftShine    = { "CastingFX", 0.0009765625, 0.5400390625, 0.001953125, 0.46875 },
    channelGlow   = { "CastingFX", 0.9423828125, 0.9833984375, 0.34375, 0.38671875 },
    channelWisp   = { "CastingFX", 0.7939453125, 0.8955078125, 0.27734375, 0.33984375 },
    channelSparkles1 = { "CastingFX", 0.9423828125, 0.9892578125, 0.39453125, 0.423828125 },
    channelSparkles2 = { "CastingFX", 0.0009765625, 0.064453125, 0.953125, 0.986328125 },
    shield       = { "Targeting", 0.24609375, 0.30078125, 0.7578125, 0.8203125 },
    elite        = { "Targeting", 0.00390625, 0.31640625, 0.00390625, 0.31640625 },
    rareelite    = { "Targeting", 0.32421875, 0.63671875, 0.00390625, 0.31640625 },
    rare         = { "Rare", 0.318359375, 0.419921875, 0.564453125, 0.666015625 },
    aggro        = { "Highlights", 0.00390625, 0.82421875, 0.4765625, 0.5234375 },
    deselected   = { "Highlights", 0.00390625, 0.82421875, 0.53125, 0.578125 },
}

local styles = {
    thin = { healthHeight = 13, castHeight = 6 },
    large = { healthHeight = 20, castHeight = 6, nameInside = true },
    block = { healthHeight = 20, castHeight = 16, nameInside = true, castInside = true },
    castfocus = { healthHeight = 13, castHeight = 16, castInside = true },
}

local sizes = {
    small = { horizontal = 0.75, vertical = 0.8, classification = 0.8, aura = 0.75 },
    medium = { horizontal = 1, vertical = 1, classification = 1, aura = 1 },
    large = { horizontal = 1.25, vertical = 1.25, classification = 1.25, aura = 1.25 },
    extralarge = { horizontal = 1.4, vertical = 1.4, classification = 1.4, aura = 1.4 },
    huge = { horizontal = 1.6, vertical = 1.6, classification = 1.6, aura = 1.6 },
}

local style, size = styles.thin, sizes.small

local function SetAtlas(texture, key, fraction, startFraction, topFraction, bottomFraction)
    local entry = atlas[key]
    if texture.atlasKey ~= key then
        texture:SetTexture(art .. entry[1] .. ".blp")
        texture.atlasKey = key
    end
    local left, right, top, bottom = unpack(entry, 2, 5)
    local spanX, spanY = right - left, bottom - top
    texture:SetTexCoord(left + spanX * (startFraction or 0), left + spanX * (fraction or 1),
        top + spanY * (topFraction or 0), top + spanY * (bottomFraction or 1))
end

local function Atlas(parent, layer, key)
    local texture = parent:CreateTexture(nil, layer)
    SetAtlas(texture, key)
    return texture
end

local function Edges(region, anchor, left, top, right, bottom)
    region:SetPoint("TOPLEFT", anchor, "TOPLEFT", left, top)
    region:SetPoint("BOTTOMRIGHT", anchor, "BOTTOMRIGHT", right, bottom)
end

local function Label(parent, justification)
    local label = parent:CreateFontString(nil, "OVERLAY")
    label:SetJustifyH(justification)
    label:SetWordWrap(false)
    label:SetTextColor(1, 1, 1)
    return label
end

local function LabelLayer(parent)
    local frame = CreateFrame("Frame", nil, parent)
    frame:SetAllPoints(parent)
    -- The bar artwork is one frame level above the parent. Mados leaves
    -- HIGHLIGHT off on these frames, so put the labels on a higher frame.
    frame:SetFrameLevel(parent:GetFrameLevel() + 2)
    return frame
end

local function RangeFraction(bar)
    local minimum, maximum = bar:GetMinMaxValues()
    if maximum <= minimum then return 0 end
    return math.max(0, math.min(1, (bar:GetValue() - minimum) / (maximum - minimum)))
end

local function SetFill(fill, key, width, fraction)
    SetShown(fill, fraction > 0)
    if fraction > 0 then
        fill:SetWidth(width * fraction)
        SetAtlas(fill, key, fraction)
    end
end

local function GetUnitCast(unit)
    local name, _, _, icon, startTime, endTime, craft, _, shield = UnitCastingInfo(unit)
    local channel = not name
    if channel then
        name, _, _, icon, startTime, endTime, craft, shield = UnitChannelInfo(unit)
    end
    if not name or not startTime or not endTime or endTime <= startTime then return end

    local now = GetTime() * 1000
    local elapsed = channel and endTime - now or now - startTime
    local fraction = math.max(0, math.min(1, elapsed / (endTime - startTime)))
    return name, icon, fraction, channel, shield, craft
end

appearance.art = art
appearance.Atlas = Atlas
appearance.SetAtlas = SetAtlas
appearance.Edges = Edges
appearance.SetFill = SetFill
appearance.SetShown = SetShown
appearance.RangeFraction = RangeFraction

local function UpdateAuras(icons, plate, unit)
    for i, aura in ipairs(icons) do
        local icon, count, duration, expires
        if plate then
            local _, _, texture, stacks, _, lifetime, expiration = CenturionNamePlateDebuff(plate, i)
            icon, count, duration, expires = texture, stacks, lifetime, expiration
        elseif unit then
            local _, _, texture, stacks, _, lifetime, expiration = UnitDebuff(unit, i, "PLAYER")
            icon, count, duration, expires = texture, stacks, lifetime, expiration
        end

        if icon then
            aura.texture:SetTexture(icon)
            aura.count:SetText((count or 0) > 1 and count or "")
            duration, expires = duration or 0, expires or 0
            if aura.expires ~= expires or aura.duration ~= duration then
                aura.expires, aura.duration = expires, duration
                aura.cooldown:SetCooldown(expires - duration, duration)
            end
        end
        SetShown(aura, icon)
    end
end

local nativeLayers = { "BACKGROUND", "BORDER", "ARTWORK", "OVERLAY" }

local function Attach(plate, source)
    local view = CreateFrame("Frame", nil, plate)
    view:SetPoint("BOTTOM", plate, "BOTTOM")
    view:SetFrameLevel(plate:GetFrameLevel() + 1)
    view:SetScale(plateScale)
    view:EnableMouse(false)

    local health = CreateFrame("Frame", nil, view)
    local track = Atlas(health, "BACKGROUND", "healthTrack")
    Edges(track, health, -2, 3 * verticalScale, 6, -6 * verticalScale)
    local healthFill = Atlas(health, "ARTWORK", "health")
    healthFill:SetPoint("TOPLEFT", health)
    healthFill:SetPoint("BOTTOMLEFT", health)
    local selected = Atlas(health, "OVERLAY", "selected")
    Edges(selected, track, -3, 2 * verticalScale, 0, 2 * verticalScale)
    local deselected = Atlas(health, "OVERLAY", "deselected")
    Edges(deselected, health, 0, verticalScale, 0, -verticalScale)
    local threat = Atlas(health, "OVERLAY", "aggro")
    threat:SetAllPoints(health)

    local levelFrame = CreateFrame("Frame", nil, view)
    levelFrame:SetPoint("TOPLEFT", health, "TOPRIGHT", 5, 3 * verticalScale)
    levelFrame:SetPoint("BOTTOMLEFT", health, "BOTTOMRIGHT", 5, -2 * verticalScale)
    local levelTrack = Atlas(levelFrame, "BACKGROUND", "level")
    levelTrack:SetAllPoints(levelFrame)
    local levelBorder = Atlas(levelFrame, "OVERLAY", "levelBorder")
    Edges(levelBorder, levelFrame, -3 * verticalScale, 3 * verticalScale, 3 * verticalScale, -4 * verticalScale)
    local labels = LabelLayer(view)
    local skull = Atlas(labels, "OVERLAY", "skull")
    skull:SetPoint("CENTER", levelFrame)
    local level = Label(labels, "CENTER")
    level:SetPoint("CENTER", levelFrame)
    local name = Label(labels, "CENTER")
    local wildforged = Label(labels, "CENTER")      -- above the name of a monster with a rarity
    wildforged:Hide()

    local raid = view:CreateTexture(nil, "OVERLAY")
    raid:SetTexture(source.raidMark:GetTexture())
    raid:SetSize(22, 22)
    raid:SetPoint("RIGHT", health, "LEFT")
    local classification = Atlas(view, "OVERLAY", "elite")
    classification:SetPoint("RIGHT", health, "LEFT")

    local cast = CreateFrame("Frame", nil, view)
    cast:SetPoint("BOTTOMLEFT", view, "BOTTOMLEFT")
    cast:SetPoint("BOTTOMRIGHT", view, "BOTTOMRIGHT")
    cast:Hide()
    local castBar = CreateFrame("Frame", nil, cast)
    local castTrack = Atlas(castBar, "BACKGROUND", "castTrack")
    castTrack:SetAllPoints(castBar)
    local castFill = Atlas(castBar, "ARTWORK", "cast")
    castFill:SetPoint("TOPLEFT", castBar)
    castFill:SetPoint("BOTTOMLEFT", castBar)
    local spark = Atlas(castBar, "OVERLAY", "spark")
    spark:SetBlendMode("ADD")
    local spell = cast:CreateTexture(nil, "ARTWORK")
    local shield = Atlas(cast, "OVERLAY", "shield")
    shield:SetPoint("RIGHT", spell)
    local castName = Label(LabelLayer(cast), "LEFT")
    castName:SetPoint("LEFT", spell, "RIGHT", 2, 0)
    castName:SetPoint("RIGHT", cast, "RIGHT", -4, 0)

    local auras = {}
    for i = 1, 12 do
        local aura = CreateFrame("Frame", nil, view)
        aura.texture = aura:CreateTexture(nil, "ARTWORK")
        aura.texture:SetAllPoints(aura)
        local border = Atlas(aura, "OVERLAY", "auraBorder")
        Edges(border, aura, -6, 5, 6, -5)
        aura.cooldown = CreateFrame("Cooldown", nil, aura)
        aura.cooldown:SetAllPoints(aura)
        aura.cooldown:SetDrawEdge(false)
        aura.cooldown:SetReverse(true)
        aura.count = Label(aura.cooldown, "RIGHT")
        aura.count:SetFont(art .. "FRIZQT__.ttf", 9, "OUTLINE")
        aura.count:SetPoint("BOTTOMRIGHT", aura, "BOTTOMRIGHT", 3, -2)
        aura:Hide()
        auras[i] = aura
    end

    local castWidth, healthWidth, appliedStyle, appliedSize
    local function Layout()
        appliedStyle, appliedSize = style, size
        local h, v = size.horizontal, size.vertical * verticalScale
        local castHeight = style.castHeight * v
        local castIconHeight = 10 * v
        local castRowHeight = style.castInside and 0 or castIconHeight
        local levelHeight = (style.nameInside and 23 or 16) * size.classification * verticalScale
        local levelWidth = 28 * size.classification
        castWidth = (190 - 2 * 12) * h
        healthWidth = castWidth - levelWidth - 5
        view:SetSize(castWidth, castHeight + castRowHeight + 2 * v + style.healthHeight * v)
        health:SetSize(healthWidth, style.healthHeight * v)
        health:SetPoint("BOTTOMLEFT", view, "BOTTOMLEFT", 0, castHeight + castRowHeight + 2 * v)
        levelFrame:SetSize(levelWidth * verticalScale, levelHeight)
        level:SetFont(art .. "FRIZQT__.ttf", 10 * v, "OUTLINE")
        skull:SetSize(levelHeight, levelHeight)
        classification:SetSize(20 * size.classification, 20 * size.classification)
        name:SetFont(art .. "FRIZQT__.ttf", 14 * v, style.nameInside and "" or "OUTLINE")
        name:ClearAllPoints()
        if style.nameInside then
            name:SetJustifyH("LEFT")
            name:SetPoint("LEFT", health, "LEFT", 4, 0)
            name:SetPoint("RIGHT", health, "RIGHT", -4, 0)
        else
            name:SetJustifyH("CENTER")
            local gap = math.max(2 * v, 3 * verticalScale)
            name:SetPoint("BOTTOMLEFT", health, "TOPLEFT", 0, gap)
            name:SetPoint("BOTTOMRIGHT", health, "TOPRIGHT", 0, gap)
        end

        local top = style.nameInside and health or name
        wildforged:SetFont(art .. "FRIZQT__.ttf", 12 * v, "OUTLINE")
        wildforged:SetText("Wildforged")        -- not before it has a font
        wildforged:SetPoint("BOTTOMLEFT", top, "TOPLEFT", 0, v)
        wildforged:SetPoint("BOTTOMRIGHT", top, "TOPRIGHT", 0, v)
        if wildforged:IsShown() then top = wildforged end

        cast:SetHeight(castHeight + castRowHeight)
        castBar:SetPoint("BOTTOMLEFT", cast, "BOTTOMLEFT", 0, castRowHeight)
        castBar:SetPoint("BOTTOMRIGHT", cast, "BOTTOMRIGHT", 0, castRowHeight)
        castBar:SetHeight(castHeight)
        spark:SetSize(4, castHeight + 8 * verticalScale)
        spell:SetSize(castIconHeight, castIconHeight)
        spell:ClearAllPoints()
        if style.castInside then
            spell:SetPoint("LEFT", cast)
        else
            spell:SetPoint("BOTTOMLEFT", cast)
        end
        shield:SetSize(10 * v, 12 * v)
        castName:SetFont(art .. "FRIZQT__.ttf", 10 * v, "OUTLINE")

        local auraSize = 25 * size.aura
        for i, aura in ipairs(auras) do
            local row = math.floor((i - 1) / 10)
            local column = (i - 1) % 10
            aura:SetSize(auraSize, auraSize)
            aura:SetPoint("BOTTOMLEFT", top, "TOPLEFT", column * auraSize, row * auraSize)
        end
    end

    Layout()

    -- Keep the native hitbox and the cast/health data used by the Rift module.
    source.hover:SetDrawLayer("BACKGROUND")
    local refreshInterval, auraInterval = 0.03, 0.1
    local sinceRefresh, sinceAuras = refreshInterval, auraInterval
    local auraGUID
    local castGUID, lastCastName
    local viewScale = plateScale
    local function Refresh(self, elapsed)
        sinceRefresh = sinceRefresh + elapsed
        sinceAuras = sinceAuras + elapsed
        if sinceRefresh < refreshInterval then return end
        sinceRefresh = 0

        if source.health:GetAlpha() == 0 then
            self:SetAlpha(0)
            return
        end
        self:SetAlpha(1)
        if appliedStyle ~= style or appliedSize ~= size then Layout() end

        local unitName = source.name:GetText()
        local guid, rank, target, unit, red, green, blue
        if CenturionNamePlateUnit then
            guid, rank, red, green, blue = CenturionNamePlateUnit(plate)
            target = guid and guid == UnitGUID("target")
        else
            -- Older Mados binaries expose stable unit tokens only for these plates.
            target = unitName and plate:GetFrameLevel() == 20 and unitName == UnitName("target")
            unit = target and "target"
            if not unit and unitName and source.hover:IsShown() and unitName == UnitName("mouseover") then
                unit = "mouseover"
            end
            guid = unit and UnitGUID(unit)
            rank = guid and UnitClassification(unit)
        end
        local focus = guid and not target and guid == UnitGUID("focus")
        local scale = plateScale * (target and 1.2 or 1)
        if scale ~= viewScale then
            self:SetScale(scale)
            viewScale = scale
        end

        name:SetText(unitName or "")
        if red then wildforged:SetTextColor(red, green, blue) end
        if not red ~= not wildforged:IsShown() then
            SetShown(wildforged, red)
            Layout()                    -- the debuffs make room for it
        end
        local isSkull = source.skull:IsShown()
        level:SetText(source.level:GetText() or "")
        level:SetTextColor(source.level:GetTextColor())
        SetShown(skull, isSkull)
        SetShown(level, not isSkull and source.level:IsShown())

        SetFill(healthFill, "health", healthWidth, RangeFraction(source.health))
        healthFill:SetVertexColor(source.health:GetStatusBarColor())
        SetShown(selected, target or focus)
        SetShown(levelBorder, target or focus)
        SetShown(deselected, not target and not focus)
        if focus then
            selected:SetVertexColor(1, 0.49, 0.039)
            levelBorder:SetVertexColor(1, 0.49, 0.039)
        elseif target then
            selected:SetVertexColor(1, 1, 1)
            levelBorder:SetVertexColor(1, 1, 1)
        end
        local hasThreat = source.threat:IsShown()
        if hasThreat then threat:SetVertexColor(source.threat:GetVertexColor()) end
        SetShown(threat, hasThreat)

        local marked = source.raidMark:IsShown()
        if marked then raid:SetTexCoord(source.raidMark:GetTexCoord()) end
        SetShown(raid, marked)
        local classificationIcon
        if rank == "rareelite" or rank == "rare" then
            classificationIcon = rank
        elseif source.elite:IsShown() then
            classificationIcon = "elite"
        end
        if classificationIcon then SetAtlas(classification, classificationIcon) end
        SetShown(classification, classificationIcon and not marked)

        local castEnabled = GetCVar("showVKeyCastbar") == "1"
        local liveCast, liveIcon, liveFraction, liveChannel, liveShield, craft
        if castEnabled and guid then
            if CenturionNamePlateCast then
                liveCast, liveIcon, liveFraction, liveChannel, liveShield = CenturionNamePlateCast(plate)
            elseif unit then
                liveCast, liveIcon, liveFraction, liveChannel, liveShield, craft = GetUnitCast(unit)
            end
        end
        local casting = castEnabled and not craft and (liveCast or source.cast:IsShown())
        if guid ~= castGUID or not casting then
            castGUID, lastCastName = guid, nil
        end
        if casting then
            lastCastName = liveCast or lastCastName
            local unkickable = liveCast and liveShield or (not liveCast and source.castShield:IsShown())
            local fraction = liveFraction or RangeFraction(source.cast)
            local r, g, b, a = source.cast:GetStatusBarColor()
            local interrupted = not liveCast and r > 0.95 and g < 0.05 and b < 0.05
            local fill = "cast"
            if interrupted then
                fill = "interrupted"
            elseif unkickable then
                fill = "unkickable"
            elseif liveChannel then
                fill = "channel"
            end
            SetFill(castFill, fill, castWidth, fraction)
            cast:SetAlpha(liveCast and 1 or a)
            spark:SetPoint("CENTER", castBar, "LEFT", castWidth * fraction, 0)
            SetShown(spark, fraction > 0 and fraction < 1 and not interrupted)
            local icon = liveIcon or (source.castIcon:IsShown() and source.castIcon:GetTexture())
            if icon and not unkickable then spell:SetTexture(icon) end
            SetShown(spell, icon and not unkickable)
            SetShown(shield, unkickable)
            castName:SetText(lastCastName or "")
        end
        SetShown(cast, casting)

        if guid ~= auraGUID or (guid and sinceAuras >= auraInterval) then
            sinceAuras, auraGUID = 0, guid
            UpdateAuras(auras, guid and CenturionNamePlateDebuff and plate, unit)
        end
    end

    plate:HookScript("OnShow", function()
        -- Mados recycles these frames. Refresh the new unit on its first update.
        sinceRefresh, sinceAuras = refreshInterval, auraInterval
        castGUID, lastCastName = nil, nil
    end)
    view:SetScript("OnUpdate", Refresh)
    return function(active)
        if active then
            for _, layer in ipairs(nativeLayers) do plate:DisableDrawLayer(layer) end
            source.health:DisableDrawLayer("ARTWORK")
            source.cast:DisableDrawLayer("ARTWORK")
            sinceRefresh, sinceAuras = refreshInterval, auraInterval
            auraGUID, castGUID, lastCastName = nil, nil, nil
            UpdateAuras(auras)
            view:Show()
            if plate:IsShown() then Refresh(view, 0) end
        else
            view:Hide()
            for _, layer in ipairs(nativeLayers) do plate:EnableDrawLayer(layer) end
            source.health:EnableDrawLayer("ARTWORK")
            source.cast:EnableDrawLayer("ARTWORK")
        end
    end
end

local function GetPreferences()
    local saved = CENTURION_FOREVER_NAMEPLATES
    if type(saved) ~= "table" then
        saved = {}
        CENTURION_FOREVER_NAMEPLATES = saved
    end
    return saved
end

appearance.GetPreferences = GetPreferences

local function LoadPreferences()
    local saved = GetPreferences()
    style = styles[saved.style] or styles.thin
    size = sizes[saved.size] or sizes.small
    return saved
end

SLASH_CENTURIONFOREVERPLATES1 = "/foreverplates"
SlashCmdList.CENTURIONFOREVERPLATES = function(message)
    local option, value = message:lower():match("^(%S+)%s*(.-)%s*$")
    local saved = LoadPreferences()
    if option == "style" and styles[value] then
        saved.style = value
    elseif option == "size" and sizes[value] then
        saved.size = value
    elseif option == "castbar" and value == "" and appearance.TogglePlayerCastBar then
        appearance.TogglePlayerCastBar()
        return
    else
        DEFAULT_CHAT_FRAME:AddMessage("/foreverplates style thin | large | block | castfocus")
        DEFAULT_CHAT_FRAME:AddMessage("/foreverplates size small | medium | large | extralarge | huge")
        if appearance.TogglePlayerCastBar then
            DEFAULT_CHAT_FRAME:AddMessage("/foreverplates castbar")
        end
        return
    end
    LoadPreferences()
end

local driver = CreateFrame("Frame")
driver:Hide()
local world, childCount
local attached = {}

local function ScanNameplates()
    if not WorldFrame then return end
    if world ~= WorldFrame then
        world, childCount, attached = WorldFrame, nil, {}
    end
    -- The world render can allocate a plate after Lua's updates. Check for it
    -- at the next update, before its first draw, rather than waiting on a timer.
    local count = world:GetNumChildren()
    if count == childCount then return end
    childCount = count
    for _, plate in ipairs({ world:GetChildren() }) do
        if not attached[plate] then
            local source = ReadPlate(plate)
            if source then
                local setActive = Attach(plate, source)
                attached[plate] = setActive
                setActive(true)
            end
        end
    end
end

driver:SetScript("OnUpdate", ScanNameplates)

-- Interface > Nameplates: the switch, then its style and size
-- (the same two settings /foreverplates style and /foreverplates size change).
local SetNameplatesEnabled
local section = CenturionOptions.Section(CenturionNameplateOptionsPanel, "look")
local check = section:Check("CenturionForeverNameplatesCheck", "WoW Forever Style",
    "Use WoW Forever styling for nameplates and their spell casts.",
    function() return GetPreferences().enabled ~= false end,
    function(on)
        GetPreferences().enabled = on
        SetNameplatesEnabled(on)
    end)

local row = section:Row(30, 0)
local function Choice(name, label, key, fallback, choices, width, x)
    local text = row:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    text:SetPoint("LEFT", row, "LEFT", x, 2)
    text:SetText(label)
    local drop = CenturionOptions.MakeDropDown(section, name, width, choices,
        function()
            local value = GetPreferences()[key]
            for _, choice in ipairs(choices) do
                if choice[1] == value then return value end
            end
            return fallback
        end,
        function(value)
            GetPreferences()[key] = value
            LoadPreferences()
        end)
    -- the template's art starts 16 px left of the box it draws
    drop:SetPoint("LEFT", text, "RIGHT", -8, -2)
    return drop
end
Choice("CenturionForeverNameplatesStyle", "Style", "style", "thin",
    { { "thin", "Thin" }, { "large", "Large" }, { "block", "Block" }, { "castfocus", "Cast focus" } }, 90, 28)
Choice("CenturionForeverNameplatesSize", "Size", "size", "small",
    { { "small", "Small" }, { "medium", "Medium" }, { "large", "Large" }, { "extralarge", "Extra large" },
        { "huge", "Huge" } }, 100, 196)

SetNameplatesEnabled = function(enabled)
    check:SetChecked(enabled)
    for _, setActive in pairs(attached) do setActive(enabled) end
    if enabled then
        local saved = GetPreferences()
        if not saved.castBarsInitialized then
            SetCVar("showVKeyCastbar", "1")
            saved.castBarsInitialized = true
        end
        childCount = nil
        driver:Show()
        ScanNameplates()
    else
        driver:Hide()
    end
end

driver:RegisterEvent("PLAYER_LOGIN")
driver:SetScript("OnEvent", function(self)
    SetNameplatesEnabled(LoadPreferences().enabled ~= false)
    self:UnregisterEvent("PLAYER_LOGIN")
end)
