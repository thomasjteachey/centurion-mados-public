-- Bram Ironfit. The server supplies three previews, a talent action, fourteen
-- gear actions, a faction switch and an exit. Only the two actions need confirmation.
local event, dialog = "CENTURION_OUTFITTER_SHOW", "CENTURION_OUTFITTER_CONFIRM"
local frame = CreateFrame("Frame", "CenturionOutfitter", UIParent)
frame:Hide()
frame:SetSize(486, 450)
frame:SetPoint("CENTER")
frame:SetFrameStrata("HIGH")
frame:SetClampedToScreen(true)
frame:EnableMouse(true)
frame:SetMovable(true)
frame:RegisterForDrag("LeftButton")
frame:SetScript("OnDragStart", frame.StartMoving)
frame:SetScript("OnDragStop", frame.StopMovingOrSizing)
frame:SetBackdrop({edgeFile="Interface\\DialogFrame\\UI-DialogBox-Border", edgeSize=32})
table.insert(UISpecialFrames, "CenturionOutfitter")

local function rect(parent, layer, x, y, w, h, r, g, b, a)
    local tex = parent:CreateTexture(nil, layer)
    tex:SetPoint("TOPLEFT", x, -y)
    tex:SetSize(w, h)
    tex:SetTexture(r, g, b, a or 1)
    return tex
end

local function label(parent, font, x, y, width, text, align)
    local f = parent:CreateFontString(nil, "OVERLAY", font)
    f:SetPoint("TOPLEFT", x, -y)
    f:SetWidth(width)
    f:SetJustifyH(align or "LEFT")
    f:SetText(text)
    return f
end

local function button(name, x, y, w, h, action)
    local b = CreateFrame("Button", "CenturionOutfitter"..name, frame, action and "UIPanelButtonTemplate" or nil)
    b:SetPoint("TOPLEFT", x, -y)
    b:SetSize(w, h)
    if action then
        b:SetText(action)
    else
        rect(b, "HIGHLIGHT", 0, 0, w, h, 1, .88, .58, .09)
    end
    return b
end

local page, entries, pending, waiting
local tabs, sources = {}, {}
local stamina = false
local function clearPrompt()
    pending = nil
    StaticPopup_Hide(dialog)
end

local function send(index, confirmed)
    if waiting or not page then return end
    clearPrompt()
    waiting = true
    SelectGossipOption(index, nil, confirmed)
end

rect(frame, "BACKGROUND", 11, 11, 464, 428, .055, .064, .085)
rect(frame, "ARTWORK", 12, 12, 462, 57, .108, .119, .147)
rect(frame, "ARTWORK", 12, 69, 462, 1, .53, .41, .21)
local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
close:SetPoint("TOPRIGHT", -8, -8)
close:SetScript("OnClick", function() frame:Hide() end)
local icon = rect(frame, "ARTWORK", 28, 22, 36, 36, 1, 1, 1)
icon:SetTexture("Interface\\Icons\\Trade_BlackSmithing")
icon:SetTexCoord(.07, .93, .07, .93)
label(frame, "GameFontNormalLarge", 76, 23, 255, "Bram Ironfit")
local active = label(frame, "GameFontHighlightSmall", 77, 44, 335, "")

for i = 1, 3 do
    local tab = button("Build"..i, 27 + (i-1)*146, 84, 140, 36)
    tabs[i] = tab
    tab.bg = rect(tab, "BACKGROUND", 0, 0, 140, 36, .1, .12, .15)
    tab.line = rect(tab, "ARTWORK", 0, 34, 140, 2, 1, .74, .25)
    tab.icon = rect(tab, "ARTWORK", 8, 7, 22, 22, 1, 1, 1)
    tab.icon:SetTexCoord(.07, .93, .07, .93)
    tab.title = label(tab, "GameFontHighlight", 35, 12, 101, "", "CENTER")
    tab:SetScript("OnClick", function()
        if page and page % 3 + 1 ~= i then send(i) end
    end)
end

local talents = label(frame, "GameFontHighlight", 29, 136, 292, "")
local detail = label(frame, "GameFontHighlightSmall", 29, 155, 292, "")
local respec = button("Respec", 325, 135, 134, 30, "Respec")
rect(frame, "ARTWORK", 27, 183, 432, 1, .28, .26, .22)
label(frame, "GameFontNormal", 28, 198, 210, "Gear sources")

-- Use horizontal strips so the rounded ends don't depend on a client texture pack.
local function capsule(parent, layer, x, y, width, height)
    local strips = {}
    local function strip(inset, top, h)
        strips[#strips+1] = rect(parent, layer, x+inset, y+top, width-2*inset, h, 1, 1, 1)
    end
    for i, inset in ipairs({5, 3, 2, 1}) do
        strip(inset, i-1, 1)
        strip(inset, height-i, 1)
    end
    strip(0, 4, height-8)
    return function(r, g, b)
        for _, tex in ipairs(strips) do tex:SetTexture(r, g, b, 1) end
    end
end

local function switch(name, x, y, width)
    local b = button(name, x, y, width, 30)
    local track = capsule(b, "BACKGROUND", 0, 5, 40, 20)
    b.thumb = CreateFrame("Frame", nil, b)
    b.thumb:SetSize(14, 14)
    local knob = capsule(b.thumb, "ARTWORK", 0, 0, 14, 14)
    knob(1, .96, .85)
    function b:Paint(right, r, g, blue)
        track(r, g, blue)
        self.thumb:ClearAllPoints()
        self.thumb:SetPoint("TOPLEFT", right and 23 or 3, -8)
    end
    return b
end

local refresh
for i, name in ipairs({"Raids", "Honor gear", "Dungeons"}) do
    local b = switch("Source"..i, 28 + (i-1)*146, 219, 139)
    sources[i] = b
    b.on = true
    b.title = label(b, "GameFontHighlight", 49, 9, 90, name)
    b:SetScript("OnClick", function()
        if not page or waiting then return end
        b.on = not b.on
        refresh()
    end)
end

-- Both labels are direct targets. The switch between them flips the choice.
local function choice(name, y, caption, first, second, change)
    label(frame, "GameFontNormal", 28, y+9, 130, caption)
    local left = button(name.."Left", 160, y, 114, 30)
    local right = button(name.."Right", 334, y, 124, 30)
    local b = switch(name, 284, y, 40)
    b.left = label(left, "GameFontHighlight", 0, 9, 110, first, "RIGHT")
    b.right = label(right, "GameFontHighlight", 4, 9, 116, second)
    local function choose(value)
        if page and not waiting and b.enabled and b.value ~= value then change(value) end
    end
    left:SetScript("OnClick", function() choose(false) end)
    right:SetScript("OnClick", function() choose(true) end)
    b:SetScript("OnClick", function() choose(not b.value) end)
    function b:Update(value, enabled, r, g, blue)
        self.value, self.enabled = value, enabled
        self:Paint(value, r, g, blue)
        self.left:SetTextColor(.6, .63, .68)
        self.right:SetTextColor(.6, .63, .68)
        local selected = value and self.right or self.left
        selected:SetTextColor(1, .92, .68)
        for _, control in ipairs({left, self, right}) do
            control:SetAlpha(enabled and 1 or .4)
            if enabled then control:Enable() else control:Disable() end
        end
    end
    return b
end

local focus = choice("Focus", 261, "Stat priority", "Damage", "Stamina", function(value)
    stamina = value
    refresh()
end)
local faction = choice("Faction", 297, "Honor faction", "Alliance", "Horde", function() send(19) end)
rect(frame, "ARTWORK", 27, 339, 432, 1, .28, .26, .22)
local status = label(frame, "GameFontHighlight", 29, 355, 430, "")
local warning = label(frame, "GameFontHighlightSmall", 29, 389, 255,
    "Replaced gear is destroyed. Move items you want to keep into your bags first.")
warning:SetTextColor(1, .72, .46)
local equip = button("Equip", 293, 383, 166, 38, "Equip BiS")

refresh = function()
    clearPrompt()
    local mask = 0
    for i, b in ipairs(sources) do
        if b.on then
            mask = mask + 2^(i-1)
            b:Paint(true, .08, .48, .35)
            b.title:SetTextColor(.96, .97, 1)
        else
            b:Paint(false, .21, .24, .28)
            b.title:SetTextColor(.61, .64, .69)
        end
    end
    focus.left:SetText(entries[9]:find(" / Healing", 1, true) and "Healing" or "Damage")
    focus:Update(stamina, true, .59, .4, .12)
    if page >= 3 then
        faction:Update(true, sources[2].on, .68, .17, .14)
    else
        faction:Update(false, sources[2].on, .13, .35, .7)
    end
    local index = 4 + mask + (stamina and 7 or 0)
    if mask > 0 and entries[2*index] == "tabard" then
        equip.index = index
        equip:Enable()
        local hit = entries[2*index-1]:match(" / [^/]+ / ([^/]+)")
        local rating, target = (hit or ""):match("Hit (%d+) of (%d+)")
        if rating then
            hit = "Hit rating with current talents    |cffffd477"..rating.." / "..target.."|r"
        elseif hit == "Healing priority" then
            hit = "Healing sets have no hit target."
        end
        status:SetText(hit or "")
    else
        equip.index = nil
        equip:Disable()
        status:SetText(mask == 0 and "Choose at least one gear source." or "No usable set with these sources.")
    end
end

StaticPopupDialogs[dialog] = {
    text = "%s", button1 = "Confirm", button2 = CANCEL, timeout = 0, hideOnEscape = true,
    OnAccept = function(self)
        if pending and pending == self.data and frame:IsShown() and pending.page == page then
            local index = pending.index
            pending = nil
            if (index == 4 and entries[8] == "trainer") or index == equip.index then send(index, true) end
        end
    end,
    OnCancel = function(self)
        if pending == self.data then pending = nil end
    end,
}

local function confirm(index, text)
    if waiting or pending then return end
    pending = {page=page, index=index}
    if not StaticPopup_Show(dialog, text, nil, pending) then pending = nil end
end
respec:SetScript("OnClick", function()
    if entries[8] == "trainer" then
        confirm(4, "Replace your active talents with\n"..entries[2*(page%3)+1].."?\n\nYour gear will stay equipped.")
    end
end)
equip:SetScript("OnClick", function()
    if not equip.index then return end
    confirm(equip.index, "Equip "..tabs[page%3+1].name.." BiS?\n"..entries[2*equip.index-1]..
        "\n\nYour talents will stay the same.\n\n|cffffb580Replaced gear, including a displaced off-hand, is permanently destroyed. "..
        "Cloak and off-hand enchants may change. Move anything you want to keep into your bags first.|r")
end)

frame:SetScript("OnHide", function()
    clearPrompt()
    if page then
        page = nil
        CloseGossip()
    end
end)
frame:RegisterEvent(event)
frame:RegisterEvent("GOSSIP_CLOSED")
frame:RegisterEvent("GOSSIP_SHOW")
frame:RegisterEvent("PLAYER_LEAVING_WORLD")
frame:SetScript("OnEvent", function(_, kind, id)
    clearPrompt()
    if kind ~= event then
        page = nil
        frame:Hide()
        return
    end
    page, entries, waiting = id, {GetGossipOptions()}, false
    if #entries ~= 40 or id < 0 or id > 5 then
        page = nil
        frame:Hide()
        CloseGossip()
        return
    end
    local selected = id % 3 + 1
    active:SetText("Level 60 PvP outfitter")
    -- Eternity returns talent tabs in DBC row order, while Bram uses spec order.
    local icons = {}
    for i = 1, #tabs do
        local name, path = GetTalentTabInfo(i)
        if name then icons[name] = path end
    end
    icons.Feral = icons.Feral or icons["Feral Combat"]
    for i, tab in ipairs(tabs) do
        local title = entries[2*i-1]
        tab.name = title:match("^(.-) %(") or title
        tab.title:SetText(tab.name)
        tab.icon:SetTexture(icons[tab.name] or "Interface\\Icons\\INV_Misc_QuestionMark")
        if entries[2*i] == "tabard" then active:SetText("Active spec   |cffffda88"..tab.name.."|r") end
        if i == selected then
            tab.bg:SetTexture(.27, .21, .115, 1)
            tab.line:Show()
            tab.title:SetTextColor(1, .85, .47)
            local points, spell = title:match("%(([%d/]+)%) %- (.+)$")
            talents:SetText(points and ("PvP talents    |cffffd477"..points.."|r") or title)
            detail:SetText(entries[8] == "trainer" and (spell or "") or entries[7])
        else
            tab.bg:SetTexture(.11, .13, .17, 1)
            tab.line:Hide()
            tab.title:SetTextColor(.82, .84, .88)
        end
    end
    if entries[8] == "trainer" then respec:Enable() else respec:Disable() end
    refresh()
    frame:Show()
end)
