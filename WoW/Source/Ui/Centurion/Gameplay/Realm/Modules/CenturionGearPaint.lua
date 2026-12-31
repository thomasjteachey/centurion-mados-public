-- Gear paint: the window the transmogrifier opens to paint your own gear: all you wear at once, or one piece of it,
-- and each weapon alone. The brush, the picture and the way to the realm are in the client
-- (WorldClient/GearPainting.cpp); the realm keeps the paint with each item, says when to open and takes the price.
-- A realm without it never opens this.

local MODEL_WIDTH, MODEL_HEIGHT = 330, 480
local SWATCH, COLUMNS = 24, 6
local ZOOM_STEP, ZOOM_MOST = 0.25, 2.5

local COLORS = {
    0xF2F2F2, 0xBFBFBF, 0x8C8C8C, 0x595959, 0x2E2E2E, 0x0D0D0D,
    0xC81E1E, 0x7A1212, 0xE8641B, 0xF2B01E, 0xF5E663, 0x8A6A1F,
    0x2F8F2F, 0x1B4D1B, 0x8BC34A, 0x5C6B2E, 0x1FA39A, 0x0F5450,
    0x2A6FDB, 0x15306B, 0x7FC4F0, 0x6B35B8, 0xC23FB0, 0xF29BC1,
    0x6B4A2B, 0x3D2815, 0xA67C52, 0xD9B98C, 0xE3D3B0, 0x4A5A66,
}

local REFUSED = {
    off = "Turn your transmog on first.",
    far = "You are too far away from the transmogrifier.",
    poor = "You do not have enough to pay for that.",
    bad = "That did not arrive. Try again.",
    moved = "You do not wear the same gear any more.",
    empty = "There is no paint on your gear yet.",
    same = "Your gear already looks like that.",
    big = "That is too much detail. Use fewer colors or larger areas.",
    busy = "Still sending. Try again in a moment.",
}

local window
local price, token = 0, ""
local color, erasing = COLORS[7], false
local view = 0                                  -- 0 all that is worn, or the weapon in a hand: 1 main, 2 off, 3 ranged
local worn = { helm = true, shoulders = true, cape = true }     -- shown over the armor
local VIEWS = { [0] = "Armor", "Main hand", "Off hand", "Ranged" }
local only                                      -- the inventory slot of the one piece to paint; nil: all of it
local SLOTS = {
    [1] = "Helm", [3] = "Shoulders", [4] = "Shirt", [5] = "Chest", [6] = "Belt", [7] = "Legs",
    [8] = "Boots", [9] = "Bracers", [10] = "Gloves", [15] = "Cape", [19] = "Tabard",
}
local COVERS = { [1] = "helm", [3] = "shoulders", [15] = "cape" }

local function Refuse(why)
    UIErrorsFrame:AddMessage(REFUSED[why] or REFUSED.bad, 1.0, 0.1, 0.1, 1.0)
end

local function Channels(rgb)
    return math.floor(rgb / 65536) / 255, math.floor(rgb / 256) % 256 / 255, rgb % 256 / 255
end

-- 0 to 1
local function Opacity()
    return window.opacity:GetValue() / 100
end

local function ShowChoice()
    for _, swatch in ipairs(window.swatches) do
        if swatch.rgb == color and not erasing then swatch.chosen:Show() else swatch.chosen:Hide() end
    end
    local r, g, b = Channels(color)
    window.now:SetTexture(r, g, b, Opacity())
    window.eraser:SetChecked(erasing)
end

local function Choose(rgb)
    color, erasing = rgb, false
    ShowChoice()
end

local function ShowUndo(left)
    if left > 0 then window.undo:Enable() else window.undo:Disable() end
end

-- ------------------------------------------------------------------ one piece alone

local function ShowOnly()
    UIDropDownMenu_SetText(window.only, only and "Only: " .. SLOTS[only] or "Paint everything")
end

local function FillOnly()
    local slots = { 0, CenturionPaint_Slots() }
    for _, slot in ipairs(slots) do
        local info = UIDropDownMenu_CreateInfo()
        info.text = slot == 0 and "Everything" or SLOTS[slot]
        info.checked = (only or 0) == slot
        info.func = function() window.ChooseOnly(slot ~= 0 and slot or nil) end
        UIDropDownMenu_AddButton(info)
    end
end

-- The chosen piece may have been taken off.
local function CheckOnly()
    for _, slot in ipairs({ CenturionPaint_Slots() }) do
        if slot == only then return end
    end
    only = nil
    ShowOnly()
end

-- ------------------------------------------------------------------ the model

local function Dress()
    local model = window.model
    local has = { [0] = true, CenturionPaint_Hands() }
    if not has[view] then view = 0 end
    model:SetPosition(0, 0, 0)      -- SetUnit places the camera by where the model stands then
    if view == 0 or not CenturionPaint_Item(model, view) then
        view = 0
        model:SetUnit("player")
        CenturionPaint_Bare(model, worn.helm, worn.shoulders, worn.cape)
    end
    model:SetFacing(model.facing)
    model:SetPosition(model.zoom, 0, model.height)
    for i = 0, #VIEWS do
        local button = window.views[i]
        if has[i] then button:Enable() else button:Disable() end
        if i == view then button:LockHighlight() else button:UnlockHighlight() end
    end
    for _, check in pairs(window.worn) do
        check:SetChecked(worn[check.piece])
        if view == 0 then check:Show() else check:Hide() end
    end
    if only then CheckOnly() end
    if view == 0 then window.only:Show() else window.only:Hide() end
end

local function Look(at)
    local model = window.model
    view = at
    model.facing, model.zoom, model.height = 0, 0, 0
    Dress()
end

local function Cursor(model)
    local x, y = GetCursorPosition()
    local scale = model:GetEffectiveScale()
    return (x / scale - model:GetLeft()) / model:GetWidth(), (y / scale - model:GetBottom()) / model:GetHeight(), x / scale, y / scale
end

-- Paint takes the place of what was there, thin or not: going over a spot twice does not make it thicker.
local function Stroke(model, x1, y1, x2, y2)
    local through = math.floor((1 - Opacity()) * 255 + 0.5)
    return CenturionPaint_Stroke(model, x1, y1, x2, y2, window.size:GetValue() / 2 / model:GetHeight(), not erasing and through * 0x1000000 + color or nil, view == 0 and only or nil)
end

local function OnMouseDown(model, button)
    local x, y, screenX, screenY = Cursor(model)
    if button == "LeftButton" then
        CenturionPaint_Begin()
        ShowUndo(1)
        model.painting, model.x, model.y = true, x, y
        Stroke(model, x, y, x, y)
    elseif button == "RightButton" then
        model.turning, model.x, model.y = true, screenX, screenY
    end
end

local function OnMouseUp(model)
    model.painting, model.turning = nil, nil
end

local function OnUpdate(model)
    if model.painting then
        if not IsMouseButtonDown("LeftButton") then return OnMouseUp(model) end
        local x, y = Cursor(model)
        if x ~= model.x or y ~= model.y then
            Stroke(model, model.x, model.y, x, y)
            model.x, model.y = x, y
        end
    elseif model.turning then
        if not IsMouseButtonDown("RightButton") then return OnMouseUp(model) end
        local _, _, x, y = Cursor(model)
        model.facing = model.facing + (x - model.x) * 0.012
        model.height = math.max(-1.5, math.min(1.5, model.height + (y - model.y) * 0.004))
        model.x, model.y = x, y
        model:SetFacing(model.facing)
        model:SetPosition(model.zoom, 0, model.height)
    end
end

local function OnMouseWheel(model, delta)
    model.zoom = math.max(0, math.min(ZOOM_MOST, model.zoom + delta * ZOOM_STEP))
    if model.zoom == 0 then model.height = 0 end
    model:SetPosition(model.zoom, 0, model.height)
end

-- ------------------------------------------------------------------ the window

local function PanelButton(text, width, onClick)
    local button = CreateFrame("Button", nil, window, "UIPanelButtonTemplate")
    button:SetWidth(width)
    button:SetHeight(22)
    button:SetText(text)
    button:SetScript("OnClick", onClick)
    return button
end

local function PickColor()
    local before = color
    ColorPickerFrame.func = function()
        local r, g, b = ColorPickerFrame:GetColorRGB()
        Choose(math.floor(r * 255 + 0.5) * 65536 + math.floor(g * 255 + 0.5) * 256 + math.floor(b * 255 + 0.5))
    end
    ColorPickerFrame.hasOpacity = nil
    ColorPickerFrame.opacityFunc = nil
    ColorPickerFrame.cancelFunc = function() Choose(before) end
    ColorPickerFrame:SetFrameStrata("FULLSCREEN_DIALOG")
    ColorPickerFrame:SetColorRGB(Channels(color))
    ColorPickerFrame:Show()
end

StaticPopupDialogs.CENTURION_GEAR_PAINT = {
    text = "%s\n\nCost: %s",
    button1 = ACCEPT,
    button2 = CANCEL,
    OnAccept = function()
        local sent, why = CenturionPaint_Save()
        if not sent then return Refuse(why) end
        window.save:Disable()
        window.save:SetText("Painting...")
    end,
    timeout = 0,
    whileDead = 1,
    hideOnEscape = 1,
}

local function MakeWindow()
    window = CreateFrame("Frame", "CenturionGearPaintFrame", UIParent)
    window:SetWidth(MODEL_WIDTH + COLUMNS * SWATCH + 82)
    window:SetHeight(MODEL_HEIGHT + 120)
    window:SetPoint("CENTER", 0, 20)
    window:SetFrameStrata("DIALOG")
    window:SetToplevel(true)
    window:EnableMouse(true)
    window:SetMovable(true)
    window:SetClampedToScreen(true)
    window:RegisterForDrag("LeftButton")
    window:SetScript("OnDragStart", window.StartMoving)
    window:SetScript("OnDragStop", window.StopMovingOrSizing)
    window:SetBackdrop({
        bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
        edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
        tile = true, tileSize = 32, edgeSize = 32,
        insets = { left = 11, right = 12, top = 12, bottom = 11 },
    })
    window:Hide()
    tinsert(UISpecialFrames, "CenturionGearPaintFrame")

    local header = window:CreateTexture(nil, "ARTWORK")
    header:SetTexture("Interface\\DialogFrame\\UI-DialogBox-Header")
    header:SetWidth(300)
    header:SetHeight(64)
    header:SetPoint("TOP", 0, 12)
    local title = window:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    title:SetPoint("TOP", header, "TOP", 0, -14)
    title:SetText("Paint your gear")
    CreateFrame("Button", nil, window, "UIPanelCloseButton"):SetPoint("TOPRIGHT", -4, -4)

    local ground = CreateFrame("Frame", nil, window)
    ground:SetPoint("TOPLEFT", 22, -34)
    ground:SetWidth(MODEL_WIDTH)
    ground:SetHeight(MODEL_HEIGHT)
    ground:SetBackdrop({
        bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
        edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
        tile = true, tileSize = 16, edgeSize = 16,
        insets = { left = 4, right = 4, top = 4, bottom = 4 },
    })
    ground:SetBackdropColor(0.16, 0.17, 0.2, 1)
    ground:SetBackdropBorderColor(0.5, 0.5, 0.5)
    local wall = ground:CreateTexture(nil, "BORDER")        -- the tooltip's own background lets the world through
    wall:SetPoint("TOPLEFT", 4, -4)
    wall:SetPoint("BOTTOMRIGHT", -4, 4)
    wall:SetTexture(0.12, 0.125, 0.15, 1)

    local model = CreateFrame("PlayerModel", "CenturionGearPaintModel", ground)
    -- Its own size, not two corners: without one a model frame answers GetWidth and GetHeight with the size of
    -- the 3D model as soon as that is loaded, and the mouse and the brush are measured with them.
    model:SetPoint("TOPLEFT", 5, -5)
    model:SetWidth(MODEL_WIDTH - 10)
    model:SetHeight(MODEL_HEIGHT - 10)
    model:EnableMouse(true)
    model:EnableMouseWheel(true)
    model:SetScript("OnMouseDown", OnMouseDown)
    model:SetScript("OnMouseUp", OnMouseUp)
    model:SetScript("OnUpdate", OnUpdate)
    model:SetScript("OnMouseWheel", OnMouseWheel)
    window.model = model

    local hint = window:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
    hint:SetPoint("TOP", ground, "BOTTOM", 0, -33)
    hint:SetText("Left: paint     Right: turn     Wheel: zoom")

    window.views = {}
    for i = 0, #VIEWS do
        local button = PanelButton(VIEWS[i], MODEL_WIDTH / 4 - 2, function()
            PlaySound("igMainMenuOptionCheckBoxOn")
            Look(i)
        end)
        button:SetPoint("TOPLEFT", ground, "BOTTOMLEFT", 1 + i * MODEL_WIDTH / 4, -4)
        window.views[i] = button
    end

    window.swatches = {}
    for i, rgb in ipairs(COLORS) do
        local swatch = CreateFrame("Button", nil, window)
        swatch:SetWidth(SWATCH - 3)
        swatch:SetHeight(SWATCH - 3)
        swatch:SetPoint("TOPLEFT", ground, "TOPRIGHT", 14 + (i - 1) % COLUMNS * SWATCH, -4 - math.floor((i - 1) / COLUMNS) * SWATCH)
        local fill = swatch:CreateTexture(nil, "ARTWORK")
        fill:SetAllPoints()
        fill:SetTexture(Channels(rgb))
        swatch.chosen = swatch:CreateTexture(nil, "BACKGROUND")
        swatch.chosen:SetPoint("TOPLEFT", -2, 2)
        swatch.chosen:SetPoint("BOTTOMRIGHT", 2, -2)
        swatch.chosen:SetTexture(1, 0.82, 0, 1)
        swatch.rgb = rgb
        swatch:SetScript("OnClick", function(self)
            PlaySound("igMainMenuOptionCheckBoxOn")
            Choose(self.rgb)
        end)
        window.swatches[i] = swatch
    end
    local below = -10 - math.ceil(#COLORS / COLUMNS) * SWATCH

    window.now = window:CreateTexture(nil, "ARTWORK")
    window.now:SetWidth(22)
    window.now:SetHeight(22)
    window.now:SetPoint("TOPLEFT", ground, "TOPRIGHT", 14, below)
    PanelButton("Any color...", 112, PickColor):SetPoint("LEFT", window.now, "RIGHT", 6, 0)

    window.eraser = CreateFrame("CheckButton", "CenturionGearPaintEraser", window, "InterfaceOptionsSmallCheckButtonTemplate")
    window.eraser:SetPoint("TOPLEFT", ground, "TOPRIGHT", 10, below - 32)
    CenturionGearPaintEraserText:SetText("Eraser")
    window.eraser:SetScript("OnClick", function(self)
        PlaySound("igMainMenuOptionCheckBoxOn")
        erasing = self:GetChecked() and true or false
        ShowChoice()
    end)

    window.size = CreateFrame("Slider", "CenturionGearPaintSize", window, "OptionsSliderTemplate")
    window.size:SetWidth(COLUMNS * SWATCH - 6)
    window.size:SetPoint("TOPLEFT", ground, "TOPRIGHT", 15, below - 82)
    window.size:SetMinMaxValues(4, 80)
    window.size:SetValueStep(1)
    window.size:SetValue(20)
    CenturionGearPaintSizeText:SetText("Brush size")
    CenturionGearPaintSizeLow:SetText("Fine")
    CenturionGearPaintSizeHigh:SetText("Broad")

    window.opacity = CreateFrame("Slider", "CenturionGearPaintOpacity", window, "OptionsSliderTemplate")
    window.opacity:SetWidth(COLUMNS * SWATCH - 6)
    window.opacity:SetPoint("TOPLEFT", ground, "TOPRIGHT", 15, below - 124)
    window.opacity:SetMinMaxValues(10, 100)
    window.opacity:SetValueStep(10)
    window.opacity:SetScript("OnValueChanged", function(_, value)
        CenturionGearPaintOpacityText:SetText(format("Opacity: %.0f%%", value))
        ShowChoice()
    end)
    window.opacity:SetValue(100)
    CenturionGearPaintOpacityLow:SetText("Thin")
    CenturionGearPaintOpacityHigh:SetText("Full")

    window.undo = PanelButton("Undo", 68, function() ShowUndo(CenturionPaint_Undo()) end)
    window.undo:SetPoint("TOPLEFT", ground, "TOPRIGHT", 14, below - 167)
    PanelButton("Clear", 68, function()
        CenturionPaint_Begin()
        CenturionPaint_Clear(view == 0 and only or nil)
        ShowUndo(1)
    end):SetPoint("LEFT", window.undo, "RIGHT", 4, 0)

    window.only = CreateFrame("Frame", "CenturionGearPaintOnly", window, "UIDropDownMenuTemplate")
    window.only:SetPoint("TOPLEFT", ground, "TOPRIGHT", -4, below - 194)
    UIDropDownMenu_SetWidth(window.only, COLUMNS * SWATCH - 24)
    UIDropDownMenu_JustifyText(window.only, "LEFT")
    UIDropDownMenu_Initialize(window.only, FillOnly)
    window.ChooseOnly = function(slot)
        only = slot
        ShowOnly()
        if COVERS[slot] and not worn[COVERS[slot]] then
            worn[COVERS[slot]] = true
            Dress()
        end
    end

    -- What hides the armor under it can be put away; the weapons are not on the body at all here.
    window.worn = {}
    for i, one in ipairs({ { "Helm", "helm" }, { "Shoulders", "shoulders" }, { "Cape", "cape" } }) do
        local name = "CenturionGearPaint" .. one[1]
        local check = CreateFrame("CheckButton", name, window, "InterfaceOptionsSmallCheckButtonTemplate")
        check:SetPoint("TOPLEFT", ground, "TOPRIGHT", 10, below - 225 - (i - 1) * 21)
        _G[name .. "Text"]:SetText("Show " .. one[2])
        check.piece = one[2]
        check:SetScript("OnClick", function(self)
            PlaySound("igMainMenuOptionCheckBoxOn")
            worn[self.piece] = self:GetChecked() and true or false
            Dress()
        end)
        window.worn[i] = check
    end

    local note = window:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    note:SetPoint("TOPLEFT", ground, "TOPRIGHT", 14, below - 293)
    note:SetWidth(COLUMNS * SWATCH)
    note:SetJustifyH("LEFT")
    note:SetText("The paint stays on the item. Left and right look the same.")

    window.save = PanelButton("Paint", COLUMNS * SWATCH - 2, function()
        PlaySound("igMainMenuOption")
        local painted, washed = CenturionPaint_Changes()
        if not painted then return Refuse(washed) end
        local what = painted == 0 and format("Wash the paint off %d |4piece:pieces; of your gear?", washed)
            or format("Paint %d |4piece:pieces; of your gear like this?", painted)
        StaticPopup_Show("CENTURION_GEAR_PAINT", what, price > 0 and painted > 0 and format("%d x %s", price, token) or "free")
    end)
    window.save:SetPoint("TOPLEFT", ground, "BOTTOMRIGHT", 14, -4)
    window.cost = window:CreateFontString(nil, "ARTWORK", "GameFontNormalSmall")
    window.cost:SetPoint("BOTTOMLEFT", window.save, "TOPLEFT", 2, 6)
    window.cost:SetWidth(COLUMNS * SWATCH)
    window.cost:SetJustifyH("LEFT")

    window:SetScript("OnHide", function()
        OnMouseUp(model)
        StaticPopup_Hide("CENTURION_GEAR_PAINT")
        CenturionPaint_Close()
        PlaySound("igCharacterInfoClose")
    end)
end

-- The realm asks for it from the transmogrifier. Opened any other way it is only a look: the realm takes no painting.
function CenturionGearPaint_Open(cost, name)
    price, token = cost, name
    if not window then MakeWindow() end
    if window:IsShown() then window:Hide() end
    local model = window.model
    model.facing, model.zoom, model.height = 0, 0, 0
    view, only = 0, nil
    local opened, why = CenturionPaint_Open(model)
    if not opened then
        UIErrorsFrame:AddMessage(why == "loading" and REFUSED.busy or "You can only paint your gear in your own shape.", 1.0, 0.1, 0.1, 1.0)
        return
    end
    window.save:Enable()
    window.save:SetText("Paint")
    window.cost:SetText("Cost: " .. (price > 0 and format("%d x %s", price, token) or "free"))
    ShowUndo(0)
    ShowChoice()
    ShowOnly()
    PlaySound("igCharacterInfoOpen")
    window:Show()
    Dress()
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("UNIT_MODEL_CHANGED")
events:RegisterEvent("PLAYER_LEAVING_WORLD")
events:SetScript("OnEvent", function(_, event, prefix, message, channel, sender)
    if event == "CHAT_MSG_ADDON" then
        if prefix ~= "CCGAME" or channel ~= "WHISPER" or sender ~= UnitName("player") then return end
        local what, rest = message:match("^PAINT:(%u+):?(.*)$")
        if what == "OPEN" then
            local cost, _, name = rest:match("^(%d+):(%d):(.*)$")
            if not cost then return end
            CenturionGearPaint_Open(tonumber(cost), name)
        elseif what == "SAVED" then
            if window then window:Hide() end
            UIErrorsFrame:AddMessage("Your gear has been painted.", 1.0, 0.82, 0, 1.0)
        elseif what == "NO" then
            Refuse(rest)
            if window then
                window.save:Enable()
                window.save:SetText("Paint")
            end
        end
    elseif window and window:IsShown() then
        if event == "PLAYER_LEAVING_WORLD" then
            window:Hide()
        elseif prefix == "player" then
            Dress()
        end
    end
end)

-- ------------------------------------------------------------------ the option

CenturionOptions.Section(CenturionOptions.home, "paint", "Painted gear")
    :CVarCheck("CenturionGearPaintOthers", "gearPaintShowOthers", "Show other players' painted gear")
