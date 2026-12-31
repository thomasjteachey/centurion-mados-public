-- The Wildforge: the window where orbs change Wildforged gear. Your pieces are on the left, the chosen one with its prefixes
-- and suffixes is in the middle, every orb has its place below. A click on an orb uses it on the piece, just as using it from
-- the bags and clicking the piece does: the realm knows nothing of this window. What a piece has and why an orb does nothing
-- to it comes from the client (CenturionWildforge_Read and _Why), which has the realm's own rules.

local EMBER = 305900
-- As Path of Exile's players see them: the common ones first
local ORBS = {
    { 305907, 305908, 305909, 305911, 305910, 305913, 305916, 305912, 305914 },         -- found
    { 305915, 305917, 305918, EMBER, 305901, 305902, 305903, 305904, 305905, 305906 },
}
local SCOURING, VAAL, MIRROR = 305916, 305917, 305918
local LAST_ORB = 305918
local RARITIES = { [0] = "White", "Green", "Blue", "Purple", "Legendary" }

local WIDTH, HEIGHT = 640, 560
local CELL, COLUMNS, ROWS = 40, 4, 8
local ORB_SIZE = 44
local MODS = 4                                  -- the most prefixes, or suffixes, a piece has

local window
local pieces = {}                               -- { bag, slot, link }, bag nil for what is worn
local chosen                                    -- one of those
local shown                                     -- what its card shows: { rarity, level, lock, mods }
local pending                                   -- { orb, before } while an orb is at work
local offset = 0
local lifted                                    -- where the item on the cursor came from

local function IsOrb(id)
    return id and id >= EMBER and id <= LAST_ORB
end

local function Link(bag, slot)
    if bag then return GetContainerItemLink(bag, slot) end
    return GetInventoryItemLink("player", slot)
end

local function Read(bag, slot)
    local all = { CenturionWildforge_Read(bag, slot) }
    if not all[1] then return end
    local read = { rarity = all[1], level = all[2], lock = all[3], prefixes = {}, suffixes = {} }
    for i = 4, 99, 3 do
        if all[i + 1] == nil then break end
        table.insert(all[i] and read.prefixes or read.suffixes, { name = all[i + 1], text = all[i + 2] })
    end
    return read
end

-- What tells two states of one piece apart: its link does, but for the lock
local function State(bag, slot)
    local link = Link(bag, slot)
    local _, _, lock = CenturionWildforge_Read(bag, slot)
    return link and link .. (lock or "")
end

local function FindOrb(id)
    for bag = 0, NUM_BAG_SLOTS do
        for slot = 1, GetContainerNumSlots(bag) do
            if GetContainerItemID(bag, slot) == id then return bag, slot end
        end
    end
end

local function Scan()
    wipe(pieces)
    for slot = 1, 19 do
        if CenturionWildforge_Read(nil, slot) then
            table.insert(pieces, { slot = slot, link = Link(nil, slot) })
        end
    end
    for bag = 0, NUM_BAG_SLOTS do
        for slot = 1, GetContainerNumSlots(bag) do
            if CenturionWildforge_Read(bag, slot) then
                table.insert(pieces, { bag = bag, slot = slot, link = Link(bag, slot) })
            end
        end
    end
end

-- The chosen piece stays the chosen one when it is worn, taken off or moved to another place in the bags.
local function Follow()
    if not chosen then return end
    if not pending and Link(chosen.bag, chosen.slot) ~= chosen.link then
        for _, piece in ipairs(pieces) do
            if piece.link == chosen.link then
                chosen = piece
                return
            end
        end
    end
    for _, piece in ipairs(pieces) do
        if piece.bag == chosen.bag and piece.slot == chosen.slot then
            chosen = piece
            return
        end
    end
    chosen = nil
end

-- ------------------------------------------------------------------ drawing

local function Say(text, r, g, b)
    window.result:SetText(text or "")
    window.result:SetTextColor(r or 0.78, g or 0.7, b or 0.5)
end

local function Shade(link)
    local r, g, b = GetWildforgedColor(link)
    return r or 1, g or 1, b or 1
end

local function DrawPieces()
    local rows = math.ceil(#pieces / COLUMNS)
    offset = math.max(0, math.min(offset, rows - ROWS))
    for i, button in ipairs(window.cells) do
        local piece = pieces[offset * COLUMNS + i]
        button.piece = piece
        if piece then
            button.icon:SetTexture(GetItemIcon(piece.link))
            button.edge:SetVertexColor(Shade(piece.link))
            if piece.bag then button.worn:Hide() else button.worn:Show() end
            if piece == chosen then button.chosen:Show() else button.chosen:Hide() end
            button:Show()
        else
            button:Hide()
        end
    end
    if offset > 0 then window.up:Enable() else window.up:Disable() end
    if offset < rows - ROWS then window.down:Enable() else window.down:Disable() end
    if rows > ROWS then window.up:Show() window.down:Show() else window.up:Hide() window.down:Hide() end
    if #pieces == 0 then window.none:Show() else window.none:Hide() end
end

-- The rows that were not there before light up for a moment.
local function DrawSide(rows, mods, most, before)
    local had = {}
    for _, mod in ipairs(before or {}) do had[mod.name .. mod.text] = (had[mod.name .. mod.text] or 0) + 1 end
    for i, row in ipairs(rows) do
        local mod = mods[i]
        if mod then
            row.name:SetText(mod.name)
            row.text:SetText(mod.text)
            row.name:SetTextColor(0.55, 0.55, 1)
            local key = mod.name .. mod.text
            if before and (had[key] or 0) == 0 then row.flash = 1.6 end
            had[key] = (had[key] or 0) - 1
            row:Show()
        elseif i <= most then
            row.name:SetText("empty")
            row.name:SetTextColor(0.42, 0.38, 0.3)
            row.text:SetText("")
            row:Show()
        else
            row:Hide()
        end
        if not mod then row.flash = nil row.glow:Hide() end
    end
end

local function DrawCard(before)
    if not chosen then
        shown = nil
        window.card:Hide()
        window.empty:Show()
        return
    end
    shown = Read(chosen.bag, chosen.slot)
    window.empty:Hide()
    window.card:Show()
    local r, g, b = Shade(chosen.link)
    window.icon:SetTexture(GetItemIcon(chosen.link))
    window.iconEdge:SetVertexColor(r, g, b)
    window.name:SetText(chosen.link:match("%[(.-)%]"))
    window.name:SetTextColor(r, g, b)
    window.kind:SetText(format("%s, item level %d%s", RARITIES[shown.rarity], shown.level, chosen.bag and "" or ", worn"))
    window.lock:SetText(shown.lock and shown.lock .. ": nothing can change it" or "")
    window.prefixes.title:SetText(format("Prefixes  %d / %d", #shown.prefixes, shown.rarity))
    window.suffixes.title:SetText(format("Suffixes  %d / %d", #shown.suffixes, shown.rarity))
    DrawSide(window.prefixes, shown.prefixes, shown.rarity, before and before.prefixes)
    DrawSide(window.suffixes, shown.suffixes, shown.rarity, before and before.suffixes)
    for _, title in ipairs({ window.prefixes.title, window.suffixes.title }) do
        if shown.rarity == 0 then title:Hide() else title:Show() end
    end
    if shown.rarity == 0 then window.plain:Show() else window.plain:Hide() end
end

local function DrawOrbs()
    for _, button in ipairs(window.orbs) do
        local count = GetItemCount(button.id)
        button.icon:SetTexture(GetItemIcon(button.id))
        button.count:SetText(count > 0 and count or "")
        button.why = chosen and CenturionWildforge_Why(chosen.bag, chosen.slot, button.id) or nil
        local works = count > 0 and not button.why
        button.icon:SetDesaturated(count == 0)
        button.icon:SetAlpha(works and 1 or count > 0 and 0.35 or 0.18)
        if works and chosen then button.edge:SetVertexColor(0.85, 0.65, 0.3) else button.edge:SetVertexColor(0.3, 0.23, 0.13) end
        button.count:SetAlpha(works and 1 or 0.6)
    end
end

local function Tooltip(button)
    GameTooltip:SetOwner(button, "ANCHOR_RIGHT")
    if button.piece then
        if button.piece.bag then
            GameTooltip:SetBagItem(button.piece.bag, button.piece.slot)
        else
            GameTooltip:SetInventoryItem("player", button.piece.slot)
        end
    else
        GameTooltip:SetHyperlink("item:" .. button.id)
        local count = GetItemCount(button.id)
        if count == 0 then
            GameTooltip:AddLine("You have none.", 0.6, 0.6, 0.6)
        elseif button.why then
            GameTooltip:AddLine(button.why, 1, 0.13, 0.13, true)
        elseif chosen then
            GameTooltip:AddLine("Click to use it on the item.", 0.1, 1, 0.1)
        end
    end
    GameTooltip:Show()
end

local function DrawAll(before)
    Scan()
    Follow()
    DrawPieces()
    DrawCard(before)
    DrawOrbs()
    if GameTooltip:IsShown() then
        local owner = GameTooltip:GetOwner()
        if owner and owner.wildforge and owner:IsShown() then Tooltip(owner) end
    end
end

-- ------------------------------------------------------------------ using an orb

local function Done()
    pending = nil
    window.bar:Hide()
end

local function Refuse(why)
    Say(why, 1, 0.25, 0.2)
    PlaySound("igQuestFailed")
end

local function Spend(id)
    if not chosen or pending then return end
    local bag, slot = FindOrb(id)
    if not bag then return Refuse("You have none of those.") end
    local why = CenturionWildforge_Why(chosen.bag, chosen.slot, id)
    if why then return Refuse(why) end
    if UnitAffectingCombat("player") then return Refuse(ERR_NOT_IN_COMBAT) end
    if UnitCastingInfo("player") or UnitChannelInfo("player") then return Refuse("You are busy.") end
    if SpellIsTargeting() then SpellStopTargeting() end
    ClearCursor()
    UseContainerItem(bag, slot)
    if not SpellIsTargeting() then return end           -- the client said why not: moving, dead, not ready
    pending = { orb = id, before = shown, state = State(chosen.bag, chosen.slot), name = chosen.link, count = GetItemCount(id), till = GetTime() + 5 }
    if chosen.bag then
        UseContainerItem(chosen.bag, chosen.slot)
    else
        UseInventoryItem(chosen.slot)
    end
    if SpellIsTargeting() then
        SpellStopTargeting()
        Done()
        return Refuse("That did not work.")
    end
    Say(nil)
end

StaticPopupDialogs.CENTURION_WILDFORGE = {
    text = "%s",
    button1 = ACCEPT,
    button2 = CANCEL,
    OnAccept = function(_, id) Spend(id) end,
    timeout = 0,
    whileDead = 1,
    hideOnEscape = 1,
}

local function Click(button)
    if button.why or GetItemCount(button.id) == 0 then
        return Refuse(GetItemCount(button.id) == 0 and "You have none of those." or button.why)
    end
    if not chosen then return Refuse("Choose an item first.") end
    if pending then return end
    local ask
    if button.id == VAAL then
        ask = "Corrupt %s?\n\nThe result is up to chance, and nothing can change the item afterwards."
    elseif button.id == MIRROR then
        ask = "Use the Mirror of Kalandra to copy %s?\n\nNothing can change the copy."
    elseif button.id == SCOURING and shown.rarity >= 3 then
        ask = "Remove all modifiers from %s and make it white?"
    end
    if ask then
        StaticPopup_Hide("CENTURION_WILDFORGE")
        local popup = StaticPopup_Show("CENTURION_WILDFORGE", format(ask, chosen.link))
        if popup then popup.data = button.id end
    else
        Spend(button.id)
    end
end

-- The realm answers by changing the item, a moment after the cast.
local function Finish()
    local before, orb = pending.before, pending.orb
    local old = pending.name
    Done()
    DrawAll(before)
    if not chosen then return end
    if orb == MIRROR then
        Say("The mirror has made a copy. It is in your bags.")
    elseif orb == VAAL then
        Say(chosen.link == old and "Corrupted. It stayed as it was." or "Corrupted. It was " .. old .. ".")
    else
        Say("It was " .. old .. ".")
    end
    PlaySound("AuctionWindowClose")
end

local function Watch(_, elapsed)
    for _, side in ipairs({ window.prefixes, window.suffixes }) do
        for _, row in ipairs(side) do
            if row.flash then
                row.flash = row.flash - elapsed
                if row.flash > 0 then
                    row.glow:SetAlpha(math.min(1, row.flash) * 0.5)
                    row.glow:Show()
                else
                    row.flash = nil
                    row.glow:Hide()
                end
            end
        end
    end
    if pending then
        local name, _, _, _, from, till = UnitCastingInfo("player")
        if name then
            window.bar:SetMinMaxValues(from, till)
            window.bar:SetValue(GetTime() * 1000)
            window.bar:Show()
            pending.till = GetTime() + 3
        else
            window.bar:Hide()
        end
        local spent = GetItemCount(pending.orb) < pending.count
        if chosen and State(chosen.bag, chosen.slot) ~= pending.state or spent and (pending.orb == MIRROR or GetTime() > pending.till - 2) then
            Finish()
        elseif GetTime() > pending.till then
            Done()
            DrawAll()
        end
    elseif window.stale then
        window.stale = nil
        DrawAll()
    end
end

-- ------------------------------------------------------------------ choosing a piece

local function Choose(piece)
    if pending then return end
    chosen = piece
    Say(nil)
    StaticPopup_Hide("CENTURION_WILDFORGE")
    PlaySound("igMainMenuOptionCheckBoxOn")
    DrawAll()
end

local function ChooseAt(bag, slot)
    Scan()
    for _, piece in ipairs(pieces) do
        if piece.bag == bag and piece.slot == slot then
            Choose(piece)
            return true
        end
    end
end

-- A piece dropped on the window
local function Drop()
    if GetCursorInfo() ~= "item" or not lifted then return end
    local bag, slot = lifted.bag, lifted.slot
    ClearCursor()
    if not ChooseAt(bag, slot) then Refuse("Only Wildforged items can go in here.") end
    return true
end

hooksecurefunc("PickupContainerItem", function(bag, slot) lifted = { bag = bag, slot = slot } end)
hooksecurefunc("PickupInventoryItem", function(slot) lifted = { slot = slot } end)

-- ------------------------------------------------------------------ the window

local FLAT = "Interface\\Buttons\\WHITE8X8"

local function Panel(parent, width, height, r, g, b)
    local panel = CreateFrame("Frame", nil, parent)
    panel:SetWidth(width)
    panel:SetHeight(height)
    panel:SetBackdrop({ bgFile = FLAT, edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border", edgeSize = 14, insets = { left = 3, right = 3, top = 3, bottom = 3 } })
    panel:SetBackdropColor(r, g, b, 1)
    panel:SetBackdropBorderColor(0.55, 0.42, 0.22)
    return panel
end

local function Text(parent, font, r, g, b)
    local text = parent:CreateFontString(nil, "OVERLAY", font)
    if r then text:SetTextColor(r, g, b) end
    return text
end

-- An icon in a coloured edge
local function Slot(parent, size)
    local button = CreateFrame("Button", nil, parent)
    button.wildforge = true
    button:SetWidth(size)
    button:SetHeight(size)
    button.edge = button:CreateTexture(nil, "BACKGROUND")
    button.edge:SetTexture(FLAT)
    button.edge:SetAllPoints()
    local ground = button:CreateTexture(nil, "BORDER")
    ground:SetTexture(FLAT)
    ground:SetVertexColor(0.03, 0.025, 0.02)
    ground:SetPoint("TOPLEFT", 2, -2)
    ground:SetPoint("BOTTOMRIGHT", -2, 2)
    button.icon = button:CreateTexture(nil, "ARTWORK")
    button.icon:SetPoint("TOPLEFT", 2, -2)
    button.icon:SetPoint("BOTTOMRIGHT", -2, 2)
    button.icon:SetTexCoord(0.06, 0.94, 0.06, 0.94)
    button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
    button:SetScript("OnEnter", Tooltip)
    button:SetScript("OnLeave", function() GameTooltip:Hide() end)
    return button
end

local function Side(card, title, y)
    local side = { title = Text(card, "GameFontNormal", 0.86, 0.68, 0.36) }
    side.title:SetPoint("TOPLEFT", 16, y)
    side.title:SetText(title)
    for i = 1, MODS do
        local row = CreateFrame("Frame", nil, card)
        row:SetWidth(396)
        row:SetHeight(21)
        row:SetPoint("TOPLEFT", 12, y - 17 - (i - 1) * 22)
        local ground = row:CreateTexture(nil, "BACKGROUND")
        ground:SetTexture(FLAT)
        ground:SetVertexColor(1, 0.85, 0.55, i % 2 == 0 and 0.05 or 0.09)
        ground:SetAllPoints()
        row.glow = row:CreateTexture(nil, "BORDER")
        row.glow:SetTexture(FLAT)
        row.glow:SetVertexColor(0.9, 0.6, 0.15, 0.4)
        row.glow:SetAllPoints()
        row.glow:Hide()
        row.name = Text(row, "GameFontHighlight")
        row.name:SetPoint("LEFT", 6, 0)
        row.name:SetWidth(118)
        row.name:SetJustifyH("LEFT")
        row.text = Text(row, "GameFontHighlight", 0.9, 0.87, 0.78)
        row.text:SetPoint("LEFT", 128, 0)
        row.text:SetWidth(264)
        row.text:SetHeight(20)
        row.text:SetJustifyH("LEFT")
        side[i] = row
    end
    return side
end

local function MakeWindow()
    window = CreateFrame("Frame", "CenturionWildforgeFrame", UIParent)
    window:SetWidth(WIDTH)
    window:SetHeight(HEIGHT)
    window:SetPoint("CENTER", -120, 40)
    window:SetFrameStrata("HIGH")
    window:SetToplevel(true)
    window:EnableMouse(true)
    window:SetMovable(true)
    window:SetClampedToScreen(true)
    window:RegisterForDrag("LeftButton")
    window:SetScript("OnDragStart", window.StartMoving)
    window:SetScript("OnDragStop", window.StopMovingOrSizing)
    window:SetScript("OnReceiveDrag", Drop)
    window:SetScript("OnMouseUp", Drop)
    window:SetBackdrop({
        bgFile = FLAT,
        edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Gold-Border",
        edgeSize = 28,
        insets = { left = 9, right = 9, top = 9, bottom = 9 },
    })
    window:SetBackdropColor(0.07, 0.05, 0.035, 0.98)
    window:Hide()
    tinsert(UISpecialFrames, "CenturionWildforgeFrame")

    local title = Text(window, "GameFontNormalLarge", 0.93, 0.76, 0.42)
    title:SetPoint("TOP", 0, -18)
    title:SetText("The Wildforge")
    local line = window:CreateTexture(nil, "ARTWORK")
    line:SetTexture(FLAT)
    line:SetVertexColor(0.55, 0.42, 0.22, 0.8)
    line:SetPoint("TOPLEFT", 20, -40)
    line:SetPoint("TOPRIGHT", -20, -40)
    line:SetHeight(1)
    CreateFrame("Button", nil, window, "UIPanelCloseButton"):SetPoint("TOPRIGHT", -6, -6)

    -- your pieces
    local bag = Panel(window, COLUMNS * CELL + 14, ROWS * CELL + 46, 0.045, 0.035, 0.025)
    bag:SetPoint("TOPLEFT", 18, -48)
    bag:EnableMouseWheel(true)
    local function Scroll(_, delta)
        offset = offset - delta
        DrawPieces()
    end
    bag:SetScript("OnMouseWheel", Scroll)
    local label = Text(bag, "GameFontNormalSmall", 0.86, 0.68, 0.36)
    label:SetPoint("TOP", 0, -8)
    label:SetText("Your Wildforged gear")
    window.cells = {}
    for i = 1, ROWS * COLUMNS do
        local cell = Slot(bag, CELL - 4)
        cell:SetPoint("TOPLEFT", 9 + (i - 1) % COLUMNS * CELL, -24 - math.floor((i - 1) / COLUMNS) * CELL)
        cell.chosen = cell:CreateTexture(nil, "OVERLAY")
        cell.chosen:SetTexture("Interface\\Buttons\\CheckButtonHilight")
        cell.chosen:SetBlendMode("ADD")
        cell.chosen:SetPoint("TOPLEFT", -2, 2)
        cell.chosen:SetPoint("BOTTOMRIGHT", 2, -2)
        cell.worn = Text(cell, "NumberFontNormalSmall", 1, 0.95, 0.7)
        cell.worn:SetPoint("BOTTOMRIGHT", -3, 3)
        cell.worn:SetText("E")
        cell:SetScript("OnClick", function(self)
            if Drop() then return end
            if IsModifiedClick() and HandleModifiedItemClick(self.piece.link) then return end
            Choose(self.piece)
        end)
        cell:SetScript("OnReceiveDrag", Drop)
        window.cells[i] = cell
    end
    window.none = Text(bag, "GameFontDisableSmall")
    window.none:SetPoint("CENTER")
    window.none:SetWidth(COLUMNS * CELL - 16)
    window.none:SetText("You carry no Wildforged items. Creatures and chests drop them.")
    for i, one in ipairs({ { "up", "Up", 1 }, { "down", "Down", -1 } }) do
        local arrow = CreateFrame("Button", nil, bag)
        arrow:SetWidth(24)
        arrow:SetHeight(24)
        local art = "Interface\\ChatFrame\\UI-ChatIcon-Scroll" .. one[2]
        arrow:SetNormalTexture(art .. "-Up")
        arrow:SetPushedTexture(art .. "-Down")
        arrow:SetDisabledTexture(art .. "-Disabled")
        arrow:SetPoint("BOTTOM", i == 1 and -14 or 14, 1)
        arrow:SetScript("OnClick", function() Scroll(nil, one[3]) end)
        window[one[1]] = arrow
    end

    -- the chosen one
    local middle = Panel(window, WIDTH - COLUMNS * CELL - 14 - 42, ROWS * CELL + 46, 0.1, 0.075, 0.05)
    middle:SetPoint("TOPLEFT", bag, "TOPRIGHT", 6, 0)
    window.empty = Text(middle, "GameFontNormal", 0.6, 0.52, 0.38)
    window.empty:SetPoint("CENTER")
    window.empty:SetWidth(300)
    window.empty:SetText("Choose an item on the left, or put one in here from your bags.")
    local card = CreateFrame("Frame", nil, middle)
    card:SetAllPoints()
    window.card = card
    local item = Slot(card, 50)
    item:SetPoint("TOPLEFT", 14, -14)
    item:SetScript("OnEnter", function(self)
        self.piece = chosen
        if chosen then Tooltip(self) end
    end)
    item:SetScript("OnClick", function()
        if Drop() then return end
        if chosen and IsModifiedClick() then HandleModifiedItemClick(chosen.link) end
    end)
    item:SetScript("OnReceiveDrag", Drop)
    window.icon, window.iconEdge = item.icon, item.edge
    window.name = Text(card, "GameFontNormalLarge")
    window.name:SetPoint("TOPLEFT", item, "TOPRIGHT", 10, -1)
    window.name:SetWidth(336)
    window.name:SetHeight(34)
    window.name:SetJustifyH("LEFT")
    window.name:SetJustifyV("MIDDLE")
    window.kind = Text(card, "GameFontHighlightSmall", 0.7, 0.65, 0.55)
    window.kind:SetPoint("BOTTOMLEFT", item, "BOTTOMRIGHT", 10, 0)
    window.lock = Text(card, "GameFontNormalSmall", 1, 0.13, 0.13)
    window.lock:SetPoint("LEFT", window.kind, "RIGHT", 10, 0)
    window.prefixes = Side(card, "Prefixes", -76)
    window.suffixes = Side(card, "Suffixes", -186)
    window.plain = Text(card, "GameFontNormal", 0.6, 0.52, 0.38)
    window.plain:SetPoint("CENTER", 0, -20)
    window.plain:SetWidth(320)
    window.plain:SetText("A white item has no modifiers. An Orb of Transmutation, Alchemy or Chance gives it some.")
    window.result = Text(card, "GameFontNormal")
    window.result:SetPoint("BOTTOMLEFT", 16, 28)
    window.result:SetPoint("BOTTOMRIGHT", -16, 28)
    window.result:SetHeight(28)
    window.bar = CreateFrame("StatusBar", nil, card)
    window.bar:SetPoint("BOTTOMLEFT", 16, 12)
    window.bar:SetPoint("BOTTOMRIGHT", -16, 12)
    window.bar:SetHeight(8)
    window.bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
    window.bar:SetStatusBarColor(0.95, 0.55, 0.12)
    window.bar:SetBackdrop({ bgFile = FLAT })
    window.bar:SetBackdropColor(0, 0, 0, 0.6)
    window.bar:Hide()

    -- the orbs
    local tray = Panel(window, WIDTH - 36, 2 * (ORB_SIZE + 6) + 12, 0.045, 0.035, 0.025)
    tray:SetPoint("BOTTOMLEFT", 18, 18)
    window.orbs = {}
    for row, ids in ipairs(ORBS) do
        local from = (WIDTH - 36 - #ids * (ORB_SIZE + 6) + 6) / 2
        for i, id in ipairs(ids) do
            local orb = Slot(tray, ORB_SIZE)
            orb:SetPoint("TOPLEFT", from + (i - 1) * (ORB_SIZE + 6), -9 - (row - 1) * (ORB_SIZE + 6))
            orb.id = id
            orb.count = Text(orb, "NumberFontNormal")
            orb.count:SetPoint("BOTTOMRIGHT", -4, 4)
            orb:SetScript("OnClick", function(self)
                if IsModifiedClick() then
                    local _, link = GetItemInfo(self.id)
                    if link and HandleModifiedItemClick(link) then return end
                end
                Click(self)
            end)
            table.insert(window.orbs, orb)
        end
    end

    window:SetScript("OnUpdate", Watch)
    window:SetScript("OnHide", function()
        Done()
        StaticPopup_Hide("CENTURION_WILDFORGE")
        PlaySound("igCharacterInfoClose")
    end)
end

function CenturionWildforge_Open()
    if not window then MakeWindow() end
    if not window:IsShown() then
        Say(nil)
        PlaySound("igCharacterInfoOpen")
        window:Show()
    end
    DrawAll()
end

-- ------------------------------------------------------------------ the bags

-- While one of these is open a right click means that window's: sell, store, send, put up for sale
local function Elsewhere()
    for _, name in ipairs({ "MerchantFrame", "BankFrame", "GuildBankFrame", "TradeFrame", "SendMailFrame", "AuctionFrame" }) do
        if _G[name] and _G[name]:IsVisible() then return true end
    end
end

-- A right click on an orb opens the window, and one on a piece puts it in. Everything else is as it was.
local OnClick = ContainerFrameItemButton_OnClick
function ContainerFrameItemButton_OnClick(self, button, ...)
    if button == "RightButton" and not Elsewhere() and not SpellIsTargeting() and not CursorHasItem() then
        local bag, slot = self:GetParent():GetID(), self:GetID()
        if IsOrb(GetContainerItemID(bag, slot)) then
            return CenturionWildforge_Open()
        elseif window and window:IsShown() and CenturionWildforge_Read(bag, slot) then
            return ChooseAt(bag, slot)
        end
    end
    return OnClick(self, button, ...)
end

SLASH_CENTURIONWILDFORGE1 = "/wildforge"
SlashCmdList.CENTURIONWILDFORGE = function()
    if window and window:IsShown() then window:Hide() else CenturionWildforge_Open() end
end

local events = CreateFrame("Frame")
events:RegisterEvent("BAG_UPDATE")
events:RegisterEvent("PLAYER_EQUIPMENT_CHANGED")
events:RegisterEvent("UNIT_INVENTORY_CHANGED")
events:RegisterEvent("UNIT_SPELLCAST_INTERRUPTED")
events:RegisterEvent("UNIT_SPELLCAST_FAILED")
events:RegisterEvent("PLAYER_LEAVING_WORLD")
events:SetScript("OnEvent", function(_, event, unit, spell)
    if not window or not window:IsShown() then return end
    if event == "PLAYER_LEAVING_WORLD" then
        window:Hide()
    elseif event:find("^UNIT_SPELLCAST") then
        if pending and unit == "player" and spell == GetItemSpell(pending.orb) then
            Done()
            Refuse(event == "UNIT_SPELLCAST_FAILED" and "That did not work." or "Interrupted.")
        end
    else
        window.stale = true
    end
end)
