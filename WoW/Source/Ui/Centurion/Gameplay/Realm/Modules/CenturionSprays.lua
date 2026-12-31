-- Sprays: the key that stamps your emblem on the wall or the ground you look at, the window that
-- picks the emblem, and the card a Random Spray box shows. Placing, drawing and the talk with the
-- realm are in the client (WorldClient/Sprays.cpp); a realm without sprays shows none of this.

local FREE, FIRST_ICON, ICONS = CenturionSprays_GetCounts()

local COLUMNS, ROWS, CELL = 10, 6, 36
local CARD_SECONDS = 6

BINDING_HEADER_CENTURIONSPRAYS = "Sprays"
BINDING_NAME_CENTURION_SPRAY = "Spray your emblem"

local REFUSED = {
    soon = "You can't spray again yet.",
    dead = "You can't spray while dead.",
    hidden = "You can't spray while hidden.",
    far = "That is too far away.",
    here = "There is nowhere to spray here.",
    locked = "You have not won that spray here yet.",
}

local FREE_NAMES = {
    "Skull", "Crossed Swords", "Crown", "Flame", "Lightning", "Broken Heart",
    "Paw", "Laughing Face", "Snowflake", "Murloc", "Sheep", "Bomb",
}

local window, card
local listeners = {}        -- what shows the chosen emblem

-- ------------------------------------------------------------------ the emblem

local function Chosen()
    return tonumber(GetCVar("sprayEmblem")) or 1
end

local function Choose(number)
    SetCVar("sprayEmblem", number)
    for _, show in ipairs(listeners) do
        show()
    end
end

-- INV_Sword_39 -> Sword 39
local function NameOf(number)
    if number <= FREE then
        return FREE_NAMES[number]
    end
    local _, icon = CenturionSprays_GetPicture(number)
    if not icon then return "" end
    local name = icon:gsub("^[Ii][Nn][Vv]_", ""):gsub("^Spell_", ""):gsub("^Ability_", "")
    return (name:gsub("[_%s]+", " "):gsub("^%s+", ""):gsub("%s+$", ""):gsub("^%l", string.upper))
end

local function SetPicture(texture, number)
    texture:SetTexture((CenturionSprays_GetPicture(number)))
    if number >= FIRST_ICON then
        texture:SetTexCoord(0.07, 0.93, 0.07, 0.93)
    else
        texture:SetTexCoord(0, 1, 0, 1)
    end
end

local function Refuse(why)
    if REFUSED[why] then
        UIErrorsFrame:AddMessage(REFUSED[why], 1.0, 0.1, 0.1, 1.0)
    end
end

function CenturionSprays_Key()
    local why = CenturionSprays_Spray()
    if why then Refuse(why) end
end

SLASH_CENTURIONSPRAY1 = "/spray"
SlashCmdList.CENTURIONSPRAY = CenturionSprays_Key

-- ------------------------------------------------------------------ the window

local function Tooltip(button)
    local _, _, won = CenturionSprays_GetPicture(button.number)
    GameTooltip:SetOwner(button, "ANCHOR_RIGHT")
    GameTooltip:SetText(NameOf(button.number), 1, 1, 1)
    if won then
        GameTooltip:AddLine("Click to spray this one.")
    else
        GameTooltip:AddLine("Not yours yet: a Random Spray box holds one of these.", 1, 0.2, 0.2, 1)
    end
    GameTooltip:Show()
end

local function PictureButton(parent, size)
    local button = CreateFrame("Button", nil, parent)
    button:SetWidth(size)
    button:SetHeight(size)
    local ground = button:CreateTexture(nil, "BACKGROUND")
    ground:SetAllPoints()
    ground:SetTexture(0.32, 0.31, 0.29, 1)
    button.picture = button:CreateTexture(nil, "ARTWORK")
    button.picture:SetPoint("TOPLEFT", 1, -1)
    button.picture:SetPoint("BOTTOMRIGHT", -1, 1)
    button.chosen = button:CreateTexture(nil, "OVERLAY")
    button.chosen:SetTexture("Interface\\Buttons\\CheckButtonHilight")
    button.chosen:SetBlendMode("ADD")
    button.chosen:SetAllPoints()
    button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
    button:SetScript("OnEnter", Tooltip)
    button:SetScript("OnLeave", function() GameTooltip:Hide() end)
    button:SetScript("OnClick", function(self)
        local _, _, won = CenturionSprays_GetPicture(self.number)
        if won then
            PlaySound("igMainMenuOptionCheckBoxOn")
            Choose(self.number)
        end
    end)
    return button
end

local function ShowOn(button, number)
    local _, _, won = CenturionSprays_GetPicture(number)
    button.number = number
    SetPicture(button.picture, number)
    button.picture:SetDesaturated(not won)
    button.picture:SetAlpha(won and 1 or 0.35)
    if number == Chosen() then button.chosen:Show() else button.chosen:Hide() end
    button:Show()
    if GameTooltip:IsOwned(button) then Tooltip(button) end
end

local function UpdateGrid()
    local found = window.found
    local rows = math.ceil(#found / COLUMNS)
    FauxScrollFrame_Update(window.scroll, rows, ROWS, CELL)
    local offset = FauxScrollFrame_GetOffset(window.scroll) * COLUMNS
    for i, button in ipairs(window.icons) do
        local number = found[offset + i]
        if number then ShowOn(button, number) else button:Hide() end
    end
    for i, button in ipairs(window.free) do
        ShowOn(button, i)
    end
    local _, _, _, won = CenturionSprays_GetCounts()
    window.count:SetText(format("%d of %d won", won, ICONS))
    if #found > 0 then
        window.empty:Hide()
    else
        window.empty:SetText(won == 0 and window.mine:GetChecked()
            and "None yet. Every Random Spray box holds one you do not have."
            or "No icon like that.")
        window.empty:Show()
    end
end

local function Search()
    window.found = CenturionSprays_FindIcons(window.search:GetText(), window.mine:GetChecked())
    FauxScrollFrame_SetOffset(window.scroll, 0)
    CenturionSpraysFrameScrollScrollBar:SetValue(0)
    UpdateGrid()
end

local function Label(text, x, y)
    local label = window:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    label:SetPoint("TOPLEFT", x, y)
    label:SetText(text)
    return label
end

local function MakeWindow()
    window = CreateFrame("Frame", "CenturionSpraysFrame", UIParent)
    window:SetWidth(COLUMNS * CELL + 66)
    window:SetHeight(ROWS * CELL + 184)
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
    tinsert(UISpecialFrames, "CenturionSpraysFrame")

    local header = window:CreateTexture(nil, "ARTWORK")
    header:SetTexture("Interface\\DialogFrame\\UI-DialogBox-Header")
    header:SetWidth(300)
    header:SetHeight(64)
    header:SetPoint("TOP", 0, 12)
    local title = window:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    title:SetPoint("TOP", header, "TOP", 0, -14)
    title:SetText("Your spray")
    CreateFrame("Button", nil, window, "UIPanelCloseButton"):SetPoint("TOPRIGHT", -4, -4)

    Label("Free for everybody", 24, -36)
    window.free = {}
    local width = (COLUMNS * CELL + 18) / FREE
    for i = 1, FREE do
        local button = PictureButton(window, width - 2)
        button:SetPoint("TOPLEFT", 24 + (i - 1) * width, -52)
        window.free[i] = button
    end

    Label("Icons from Random Spray boxes", 24, -94)
    window.count = window:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    window.count:SetPoint("TOPRIGHT", -26, -95)

    window.search = CreateFrame("EditBox", "CenturionSpraysFrameSearch", window, "InputBoxTemplate")
    window.search:SetWidth(150)
    window.search:SetHeight(20)
    window.search:SetPoint("TOPLEFT", 74, -112)
    window.search:SetAutoFocus(false)
    window.search:SetScript("OnTextChanged", Search)
    window.search:SetScript("OnEscapePressed", window.search.ClearFocus)
    window.search:SetScript("OnEnterPressed", window.search.ClearFocus)
    local find = window:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    find:SetPoint("LEFT", window, "TOPLEFT", 26, -122)
    find:SetText(SEARCH)

    window.mine = CreateFrame("CheckButton", "CenturionSpraysFrameMine", window, "InterfaceOptionsSmallCheckButtonTemplate")
    window.mine:SetPoint("TOPLEFT", 244, -109)
    CenturionSpraysFrameMineText:SetText("Only the ones I have")
    window.mine:SetChecked(true)
    window.mine:SetScript("OnClick", function()
        PlaySound("igMainMenuOptionCheckBoxOn")
        Search()
    end)

    window.scroll = CreateFrame("ScrollFrame", "CenturionSpraysFrameScroll", window, "FauxScrollFrameTemplate")
    window.scroll:SetPoint("TOPLEFT", 24, -138)
    window.scroll:SetWidth(COLUMNS * CELL)
    window.scroll:SetHeight(ROWS * CELL)
    window.scroll:SetScript("OnVerticalScroll", function(self, offset)
        FauxScrollFrame_OnVerticalScroll(self, offset, CELL, UpdateGrid)
    end)
    window.icons = {}
    for row = 0, ROWS - 1 do
        for column = 0, COLUMNS - 1 do
            local button = PictureButton(window, CELL - 2)
            button:SetPoint("TOPLEFT", 24 + column * CELL, -138 - row * CELL)
            tinsert(window.icons, button)
        end
    end
    window.empty = window:CreateFontString(nil, "ARTWORK", "GameFontDisable")
    window.empty:SetPoint("CENTER", window.scroll, "CENTER")
    window.empty:SetWidth(COLUMNS * CELL - 40)

    local hint = window:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
    hint:SetPoint("BOTTOMLEFT", 26, 18)
    window.hint = hint

    window:SetScript("OnShow", function()
        PlaySound("igCharacterInfoOpen")
        local key = GetBindingKey("CENTURION_SPRAY")
        hint:SetText(key and format("Press %s to spray.", GetBindingText(key, "KEY_"))
            or "Set a key for it under Key Bindings, Sprays, or type /spray.")
        Search()
    end)
    window:SetScript("OnHide", function() PlaySound("igCharacterInfoClose") end)
    tinsert(listeners, function()
        if window:IsShown() then UpdateGrid() end
    end)
end

function CenturionSprays_Toggle()
    if not CenturionSprays_IsActive() then return end
    if not window then MakeWindow() end
    if window:IsShown() then window:Hide() else window:Show() end
end

SLASH_CENTURIONSPRAYS1 = "/sprays"
SlashCmdList.CENTURIONSPRAYS = CenturionSprays_Toggle

-- ------------------------------------------------------------------ what was in the box

local function ShowCard(number, count)
    if not card then
        card = CreateFrame("Button", "CenturionSpraysCard", UIParent)
        card:SetWidth(250)
        card:SetHeight(58)
        card:SetPoint("BOTTOM", 0, 210)
        card:SetFrameStrata("MEDIUM")
        card:SetBackdrop({
            bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
            edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
            tile = true, tileSize = 16, edgeSize = 16,
            insets = { left = 4, right = 4, top = 4, bottom = 4 },
        })
        card:SetBackdropColor(0.05, 0.05, 0.07, 0.9)
        card:SetBackdropBorderColor(0.6, 0.6, 0.6)
        card.picture = card:CreateTexture(nil, "ARTWORK")
        card.picture:SetWidth(42)
        card.picture:SetHeight(42)
        card.picture:SetPoint("LEFT", 9, 0)
        card.name = card:CreateFontString(nil, "ARTWORK", "GameFontHighlight")
        card.name:SetPoint("TOPLEFT", card.picture, "TOPRIGHT", 9, -5)
        card.name:SetWidth(180)
        card.name:SetHeight(14)
        card.name:SetJustifyH("LEFT")
        card.line = card:CreateFontString(nil, "ARTWORK", "GameFontNormalSmall")
        card.line:SetPoint("BOTTOMLEFT", card.picture, "BOTTOMRIGHT", 9, 5)
        card:SetScript("OnClick", function(self)
            PlaySound("igMainMenuOptionCheckBoxOn")
            Choose(self.number)
            self.line:SetText("Yours now.")
            self.left = 1.5
        end)
        card:SetScript("OnUpdate", function(self, elapsed)
            if not self:IsMouseOver() then self.left = self.left - elapsed end
            if self.left <= 0 then
                self:Hide()
            else
                self:SetAlpha(math.min(self.left, 1))
            end
        end)
    end
    card.number = number
    card.left = CARD_SECONDS
    card:SetAlpha(1)
    SetPicture(card.picture, number)
    card.name:SetText(NameOf(number))
    card.line:SetText("New spray. Click to use it.")
    card:Show()
    DEFAULT_CHAT_FRAME:AddMessage(format("New spray: |T%s:0|t %s (%d of %d).",
        (CenturionSprays_GetPicture(number)), NameOf(number), count, ICONS), 1, 0.82, 0)
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:SetScript("OnEvent", function(_, _, prefix, message, channel, sender)
    if prefix ~= "CCGAME" or channel ~= "WHISPER" or sender ~= UnitName("player") then return end
    local what, rest = message:match("^SPRAY:(%u+):(.*)$")
    if what == "ADD" then
        local age = tonumber((select(11, strsplit(":", rest))))
        if age and age < 1000 then
            PlaySoundFile("Interface\\Centurion\\Sprays\\Spray.wav")
        end
    elseif what == "NO" then
        Refuse(rest)
    elseif what == "GOT" then
        local number, count = rest:match("^(%d+):(%d+)$")
        if number then
            ShowCard(tonumber(number), tonumber(count))
            if window and window:IsShown() then Search() end
        end
    end
end)

-- ------------------------------------------------------------------ the options

-- A page of its own, which joins the list once the realm has said that it has sprays.
local function AddPage()
    local page = CenturionOptions.Page("CenturionSpraysOptionsPanel", "Sprays", 37,
        "Stamp your emblem on the wall or the ground in front of you.")
    CenturionOptions.Slots(page, { "yours", "others" })

    local section = CenturionOptions.Section(page, "yours", "Your spray")
    local row = section:Row(46, 4)
    local picture = PictureButton(row, 44)
    picture:SetPoint("TOPLEFT", 2, 0)
    picture:SetScript("OnClick", CenturionSprays_Toggle)
    picture.chosen:Hide()
    local name = row:CreateFontString(nil, "ARTWORK", "GameFontHighlight")
    name:SetPoint("TOPLEFT", picture, "TOPRIGHT", 10, -1)
    name:SetPoint("RIGHT", row, "RIGHT", 0, 0)
    name:SetHeight(14)
    name:SetJustifyH("LEFT")
    local choose = CreateFrame("Button", "CenturionOptionsSpraysChoose", row, "UIPanelButtonTemplate")
    choose:SetWidth(110)
    choose:SetHeight(22)
    choose:SetText("Choose...")
    choose:SetPoint("BOTTOMLEFT", picture, "BOTTOMRIGHT", 8, 0)
    choose:SetScript("OnClick", CenturionSprays_Toggle)
    section:Note("Set a key for it under Key Bindings, Sprays, or type /spray.")
    local function Show()
        picture.number = Chosen()
        SetPicture(picture.picture, picture.number)
        name:SetText(NameOf(picture.number))
    end
    tinsert(listeners, Show)
    page:HookScript("OnShow", Show)

    CenturionOptions.Section(page, "others", "Other players"):CVarCheck("CenturionOptionsSpraysOthers",
        "sprayShowOthers", "Show other players' sprays",
        "Shows the emblems other players put on walls and on the ground.")
end

local joiner = CreateFrame("Frame")
joiner:RegisterEvent("PLAYER_ENTERING_WORLD")
joiner:RegisterEvent("CHAT_MSG_ADDON")
joiner:SetScript("OnEvent", function(self)
    if not CenturionSprays_IsActive() then return end
    self:UnregisterAllEvents()
    AddPage()
end)

-- ------------------------------------------------------------------ the key

-- The key is built in, but a realm without sprays must not list it: leave out its header and its
-- one line, as CenturionLegacyHooks.lua does for its own (which these two calls may already be).
local HEADER = "HEADER_CENTURIONSPRAYS"
local LINES = 2
local innerCount, innerBinding = GetNumBindings, GetBinding
local at

local function Hidden()
    if CenturionSprays_IsActive() then return end
    if not at or innerBinding(at) ~= HEADER then
        at = nil
        for i = 1, innerCount() do
            if innerBinding(i) == HEADER then
                at = i
                break
            end
        end
    end
    return at
end

function GetNumBindings()
    return innerCount() - (Hidden() and LINES or 0)
end

function GetBinding(index, ...)
    local first = Hidden()
    if first and type(index) == "number" and index >= first then
        index = index + LINES
    end
    return innerBinding(index, ...)
end
