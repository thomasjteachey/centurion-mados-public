-- Bram's two gossip pages. Only the final, confirmed selection changes the character.
local event = "CENTURION_OUTFITTER_SHOW"
local dialog = "CENTURION_OUTFITTER_EQUIP"
local frame = CreateFrame("Frame", "CenturionOutfitter", UIParent)
frame:Hide()
frame:SetSize(416, 446)
frame:SetPoint("CENTER")
frame:SetFrameStrata("HIGH")
frame:SetClampedToScreen(true)
frame:EnableMouse(true)
frame:SetMovable(true)
frame:RegisterForDrag("LeftButton")
frame:SetScript("OnDragStart", frame.StartMoving)
frame:SetScript("OnDragStop", frame.StopMovingOrSizing)
frame:SetBackdrop({
    bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
    edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
    tile = true, tileSize = 32, edgeSize = 32,
    insets = {left=11, right=11, top=11, bottom=11},
})
table.insert(UISpecialFrames, "CenturionOutfitter")

local function label(parent, font, x, y, width, text)
    local f = parent:CreateFontString(nil, "OVERLAY", font)
    f:SetPoint("TOPLEFT", x, -y)
    f:SetWidth(width)
    f:SetJustifyH("LEFT")
    f:SetText(text)
    return f
end

local function line(y)
    local bar = frame:CreateTexture(nil, "ARTWORK")
    bar:SetSize(356, 1)
    bar:SetPoint("TOPLEFT", 30, -y)
    bar:SetTexture(.85, .67, .32, .45)
end

local function button(parent, name, x, y, width, text)
    local b = CreateFrame("Button", name, parent, "UIPanelButtonTemplate")
    b:SetSize(width, 28)
    b:SetPoint("TOPLEFT", x, -y)
    b:SetText(text)
    return b
end

local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
close:SetPoint("TOPRIGHT", -8, -8)
close:SetScript("OnClick", function() frame:Hide() end)
local icon = frame:CreateTexture(nil, "ARTWORK")
icon:SetTexture("Interface\\Icons\\Trade_BlackSmithing")
icon:SetSize(42, 42)
icon:SetPoint("TOPLEFT", 30, -23)
icon:SetTexCoord(.07,.93,.07,.93)
label(frame, "GameFontNormalLarge", 84, 25, 260, "Bram Ironfit")
label(frame, "GameFontHighlightSmall", 85, 48, 265, "Level 60 PvP outfitter   |cff9ae6a3Free|r")
line(78)

local function page()
    local p = CreateFrame("Frame", nil, frame)
    p:SetAllPoints()
    return p
end

local picker, gear = page(), page()
local rows, options, checks = {}, {}, {}
local selected, pageID, pending
local stamina = false
label(picker, "GameFontNormal", 30, 95, 350, "Choose a build")
label(picker, "GameFontHighlightSmall", 30, 115, 355, "Every preset includes gear and enchants for that build.")
label(picker, "GameFontHighlight", 30, 364, 350,
    "Next, choose your gear sources and stat preference. You can review your choice before equipping anything.")
for i = 1, 4 do
    local row = CreateFrame("Button", "CenturionOutfitterBuild"..i, picker)
    rows[i] = row
    row:SetSize(356, 45)
    row:SetPoint("TOPLEFT", 30, -139 - (i-1)*50)
    local bg = row:CreateTexture(nil, "BACKGROUND")
    bg:SetAllPoints()
    bg:SetTexture(.34, .27, .14, .43)
    local hover = row:CreateTexture(nil, "HIGHLIGHT")
    hover:SetAllPoints()
    hover:SetTexture(1, .78, .31, .17)
    row.title = label(row, "GameFontNormal", 12, 7, 310, "")
    row.detail = label(row, "GameFontHighlightSmall", 12, 25, 310, "")
    label(row, "GameFontNormalLarge", 331, 12, 20, ">")
    row:SetScript("OnClick", function()
        selected = row.choice
        SelectGossipOption(i)
    end)
end

local heading = label(gear, "GameFontNormal", 30, 94, 357, "")
label(gear, "GameFontHighlightSmall", 30, 126, 355, "ALLOWED SOURCES")
label(gear, "GameFontHighlightSmall", 30, 198, 355, "STAT PREFERENCE")
local output = button(gear, "CenturionOutfitterOutput", 30, 217, 175, "Damage")
local health = button(gear, "CenturionOutfitterStamina", 211, 217, 175, "Stamina")
local armorLabel = label(gear, "GameFontHighlightSmall", 30, 261, 355, "RANK 13 ARMOR")
local divider = gear:CreateTexture(nil, "ARTWORK")
divider:SetSize(356, 1)
divider:SetPoint("TOPLEFT", 30, -406)
divider:SetTexture(.85, .67, .32, .45)
local alliance = button(gear, "CenturionOutfitterAlliance", 30, 280, 175, "Alliance")
local horde = button(gear, "CenturionOutfitterHorde", 211, 280, 175, "Horde")
local summary = label(gear, "GameFontNormal", 30, 324, 352, "")
local detail = label(gear, "GameFontHighlightSmall", 30, 361, 352, "")
label(gear, "GameFontNormalSmall", 30, 422, 352,
    "|cffffb580Replaced equipment is permanently destroyed. Move anything you want to keep into your bags first.|r")
local back = button(gear, "CenturionOutfitterBack", 30, 457, 105, "Back")
local apply = button(gear, "CenturionOutfitterApply", 149, 457, 237, "Equip")
back:SetScript("OnClick", function()
    pending = nil
    StaticPopup_Hide(dialog)
    SelectGossipOption(15)
end)

local function respec()
    return (pageID - 1) % 6 >= 3
end

local function switchArmor()
    pending = nil
    StaticPopup_Hide(dialog)
    alliance:Disable()
    horde:Disable()
    apply.index = nil
    apply:Disable()
    SelectGossipOption(16)
end
alliance:SetScript("OnClick", switchArmor)
horde:SetScript("OnClick", switchArmor)

local function refresh()
    if pending then
        pending = nil
        StaticPopup_Hide(dialog)
    end
    -- Server order is 7 non-empty source masks, then the same 7 for stamina.
    local mask = 0
    for i, check in ipairs(checks) do
        if check:GetChecked() then mask = mask + 2^(i-1) end
    end
    local useHorde = pageID > 6
    alliance:SetText(useHorde and "Alliance" or "|cff78bdff> Alliance|r")
    horde:SetText(useHorde and "|cffff8974> Horde|r" or "Horde")
    alliance:Disable()
    horde:Disable()
    if checks[2]:GetChecked() then
        armorLabel:SetText("RANK 13 ARMOR")
        if useHorde then alliance:Enable() else horde:Enable() end
    else
        armorLabel:SetText("RANK 13 ARMOR   /   Requires honor gear")
    end
    local index = mask + (stamina and 7 or 0)
    local choice = mask > 0 and options[index]
    local healing = options[1]:find(" / Healing / ", 1, true)
    output:SetText((not stamina and "|cffffd35a> " or "") .. (healing and "Healing" or "Damage") .. "|r")
    health:SetText((stamina and "|cffffd35a> " or "") .. "Stamina|r")
    summary:SetText(choice or "Select at least one source.")
    apply.index = nil
    apply:Disable()
    if not choice then
        detail:SetText("")
    elseif choice:find("Unavailable", 1, true) then
        detail:SetText("Check your weapon training or enable another source.")
    else
        apply.index = index
        apply:Enable()
        detail:SetText(healing and "Healing builds prioritize throughput and mana over hit." or
            "Gear hit rating toward the same-level PvP target after talents. A limited pool may fall short.")
    end
end

for i, name in ipairs({"Raids", "Honor gear", "Dungeons"}) do
    local box = CreateFrame("CheckButton", "CenturionOutfitterSource"..i, gear, "UICheckButtonTemplate")
    box:SetPoint("TOPLEFT", 25 + (i-1)*120, -147)
    box:SetSize(29, 29)
    box:SetChecked(true)
    box:SetHitRectInsets(0, -82, 0, 0)
    label(box, "GameFontHighlight", 30, 8, 87, name)
    box:SetScript("OnClick", refresh)
    checks[i] = box
end
output:SetScript("OnClick", function() stamina = false refresh() end)
health:SetScript("OnClick", function() stamina = true refresh() end)

StaticPopupDialogs[dialog] = {
    text = "%s\n\n|cffffb580Replaced gear, including any displaced off-hand, will be permanently destroyed. Move anything you want to keep into your bags first.|r",
    button1 = "Confirm", button2 = CANCEL, timeout = 0, hideOnEscape = true,
    OnAccept = function(self)
        if pending and pending == self.data and frame:IsShown() and pageID == pending.page and
                apply.index == pending.index then
            local index = pending.index
            pending = nil
            apply:Disable()
            SelectGossipOption(index, nil, true)
        end
    end,
    OnCancel = function() pending = nil end,
}
apply:SetScript("OnClick", function()
    if not apply.index then return end
    local prompt = respec() and "Replace active talents and equip gear?" or "Keep talents and equip gear?"
    pending = {page = pageID, index = apply.index}
    StaticPopup_Show(dialog, prompt.."\n"..selected.."\n"..options[apply.index], nil, pending)
end)

local function clear()
    pending = nil
    StaticPopup_Hide(dialog)
end
frame:SetScript("OnHide", function()
    clear()
    if pageID then
        pageID, selected = nil, nil
        CloseGossip()
    end
end)
frame:RegisterEvent(event)
frame:RegisterEvent("GOSSIP_CLOSED")
frame:RegisterEvent("GOSSIP_SHOW")
frame:RegisterEvent("PLAYER_LEAVING_WORLD")
frame:SetScript("OnEvent", function(_, kind, id)
    if kind ~= event then
        pageID, selected = nil, nil
        frame:Hide()
        return
    end
    clear()
    pageID = id
    local entries = {GetGossipOptions()}
    if id == 0 then
        selected = nil
        frame:SetHeight(446)
        gear:Hide()
        picker:Show()
        for i, row in ipairs(rows) do
            local text, role = entries[2*i-1], entries[2*i]
            if role == "tabard" or role == "trainer" then
                row.choice = text
                local title, info = text:match("^(.-) %- (.+)$")
                row.title:SetText(title or text)
                row.detail:SetText(role == "tabard" and ("Gear only  /  "..(info or "")) or (info or "PvP preset"))
                row:Show()
            else
                row:Hide()
            end
        end
    else
        if #entries ~= 32 or not selected then
            frame:Hide()
            return
        end
        frame:SetHeight(509)
        picker:Hide()
        gear:Show()
        heading:SetText(selected)
        apply:SetText(respec() and "Respec and equip" or "Equip gear")
        for i = 1, 14 do options[i] = entries[2*i-1] end
        refresh()
    end
    frame:Show()
end)
