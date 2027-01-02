-- The screen over the Gurubashi Arena: the Context Window, a small bar that says what is on while you are near it (off
-- until it is turned on in Options > Interface > Display or in Edit Mode, which also moves it; its texts name no place,
-- because other zones may use it too), and the window where a
-- video or a saved arena match is queued for gold, by those who talk to the goblin beside the arena master. Staff with .gm on need neither
-- gold nor goblin, and get buttons on the rows to change the order and to take something out. The screen, the player and the talk with the realm are in the client
-- (WorldClient/ArenaScreen.cpp); a realm without a screen shows none of this.

local ROWS, ROW = 8, 18
local ASK_AFTER = 0.4           -- seconds after the last letter typed
local LOOK_EVERY = 0.2

local REFUSED = {
    npc = "Talk to Flicks Reelspinner beside the arena master to put something on.",
    far = "You are too far from the screen.",
    muted = "You can't put anything on while you are muted.",
    full = "The queue is full. Try again when something is over.",
    long = "That video is too long.",
    video = "That video can't be shown here.",
    price = "Somebody was quicker: the price has changed.",
    gold = "You don't have enough gold.",
    replay = "That match is not saved any more.",
}

local FOUND = {
    live = "Live streams can't be shown here.",
    embed = "Its owner does not let it be shown outside YouTube, or it does not exist.",
    gone = "There is no such video.",
    slow = "YouTube does not answer. Try again.",
    browser = "Videos need Windows 10 or 11 with Microsoft Edge WebView2.",
}

local bar, window
local arranging                 -- Edit Mode is open
local found                     -- what the window would queue: code of a video or replay (its number), seconds, title
local matches = {}              -- what the realm has saved: replay, seconds, day, arena, who
local coming                    -- the same while the lines come in

local function Clock(seconds)
    seconds = math.max(math.floor(seconds), 0)
    return format("%d:%02d", seconds / 60, seconds % 60)
end

-- The realm works it out the same way (custom_arena_screen.cpp) and has the last word.
local function Price(seconds, inFront)
    local _, _, base, minute, percent = CenturionArenaScreen_GetRules()
    return math.floor((base + math.floor(minute * seconds / 60)) * (100 + percent * inFront) / 100)
end

local function Error(text)
    UIErrorsFrame:AddMessage(text, 1.0, 0.1, 0.1, 1.0)
end

-- ------------------------------------------------------------------ the window

-- Without the goblin the window only tells what is on, unless you are staff with .gm on.
local function UpdateTalk()
    local talking = select(5, CenturionArenaScreen_GetState())
    if talking == window.talking then return end
    window.talking = talking
    for _, part in ipairs(window.asking) do
        if talking then part:Show() else part:Hide() end
    end
    if talking then window.where:Hide() else window.where:Show() end
    window.Choose(false)
end

local function UpdatePrice()
    local _, count = CenturionArenaScreen_GetState()
    local longest, most = CenturionArenaScreen_GetRules()
    window.queue:Disable()
    window.cost:Hide()
    if not found then return end
    local tooLong = not found.replay and found.seconds > longest
    window.result:SetText(format("%s  |cffffffff(%s)|r", found.title, Clock(found.seconds)))
    if tooLong then
        window.note:SetText(format("Too long: videos may last up to %s.", Clock(longest)))
        return
    elseif count >= most then
        window.note:SetText(REFUSED.full)
        return
    end
    found.price = Price(found.seconds, count)
    if CenturionArenaScreen_IsStaff() then
        window.note:SetText(count == 0 and "Nothing in front of it. Free in GM mode." or format("%d in front of it. Free in GM mode.", count))
        window.queue:Enable()
        return
    end
    window.note:SetText(count == 0 and "Nothing in front of it. Costs:" or format("%d in front of it. Costs:", count))
    MoneyFrame_Update(window.cost:GetName(), found.price)
    window.cost:Show()
    if GetMoney() >= found.price then
        window.queue:Enable()
    else
        window.note:SetText("You don't have enough gold. Costs:")
    end
end

local function PickMatch(row)
    PlaySound("igMainMenuOptionCheckBoxOn")
    found = { replay = row.match.replay, seconds = row.match.seconds, title = row.match.who }
    UpdatePrice()
end

local function MatchTooltip(row)
    if not row.match then return end
    GameTooltip:SetOwner(row, "ANCHOR_RIGHT")
    GameTooltip:SetText(row.match.who, 1, 1, 1)
    GameTooltip:AddLine(format("%s, %s", row.match.arena, row.match.day))
    GameTooltip:Show()
end

local function Remove(row)
    if row.mine then
        CenturionArenaScreen_Remove(row.id)
    else
        local popup = StaticPopup_Show("CENTURION_ARENA_SCREEN_REMOVE", row.title, row.from)
        if popup then popup.data = row.id end
    end
end

StaticPopupDialogs["CENTURION_ARENA_SCREEN_REMOVE"] = {
    text = "Take \"%s\" from %s out of the queue? They get back what they paid.",
    button1 = YES, button2 = NO,
    OnAccept = function(self) CenturionArenaScreen_Remove(self.data) end,
    timeout = 0, whileDead = 1, hideOnEscape = 1,
}

-- The buttons of staff on a row of the queue.
local STAFF = {
    { "Interface\\Buttons\\UI-ScrollBar-ScrollUpButton", "Earlier", "Shift-click: show it now.",
        function(row) CenturionArenaScreen_Move(row.id, IsShiftKeyDown() and 1 or row.n - 1) end },
    { "Interface\\Buttons\\UI-ScrollBar-ScrollDownButton", "Later", "Shift-click: to the end.",
        function(row) CenturionArenaScreen_Move(row.id, IsShiftKeyDown() and 1000 or row.n + 1) end },
    { "Interface\\Buttons\\UI-Panel-MinimizeButton", "Take it out", nil, Remove },
}

local function MakeStaffButtons(row)
    row.staff = {}
    for i, about in ipairs(STAFF) do
        local art, name, more, act = unpack(about)
        local button = CreateFrame("Button", nil, row)
        button:SetWidth(18)
        button:SetHeight(i < 3 and 16 or 18)
        button:SetPoint("LEFT", 286 + (i - 1) * 17, 0)
        for state, set in pairs({ Up = "SetNormalTexture", Down = "SetPushedTexture", Disabled = "SetDisabledTexture" }) do
            button[set](button, art .. "-" .. state)
        end
        button:SetHighlightTexture(art .. "-Highlight", "ADD")
        if i < 3 then                               -- the arrows have a wide empty border
            for _, get in ipairs({ "GetNormalTexture", "GetPushedTexture", "GetDisabledTexture", "GetHighlightTexture" }) do
                button[get](button):SetTexCoord(0.2, 0.8, 0.25, 0.75)
            end
        end
        button:SetScript("OnClick", function()
            PlaySound("igMainMenuOptionCheckBoxOn")
            act(row)
        end)
        button:SetScript("OnEnter", function(self)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetText(name, 1, 1, 1)
            if more then GameTooltip:AddLine(more) end
            GameTooltip:Show()
        end)
        button:SetScript("OnLeave", function() GameTooltip:Hide() end)
        button:Hide()
        row.staff[i] = button
    end
end

-- The names make room for the buttons.
local function LayOut(row)
    local staff = not window.replays and CenturionArenaScreen_IsStaff()
    local names = window.replays and 284 or staff and 196 or 240
    if row.names == names then return end
    row.names = names
    row.name:SetWidth(names)
    row.who:SetWidth((staff and 282 or 336) - names)
    row.who:SetPoint("LEFT", names + 6, 0)
    for _, button in ipairs(row.staff) do
        if staff then button:Show() else button:Hide() end
    end
end

local function UpdateMatches()
    FauxScrollFrame_Update(window.scroll, #matches, ROWS, ROW)
    local offset = FauxScrollFrame_GetOffset(window.scroll)
    for i, row in ipairs(window.rows) do
        LayOut(row)
        local match = matches[offset + i]
        row.match = match
        if match then
            row.name:SetText(match.who)
            row.name:SetTextColor(1, 1, 1)
            row.who:SetText(match.day)
            row.length:SetText(Clock(match.seconds))
            row:EnableMouse(true)
            if found and found.replay == match.replay then row:LockHighlight() else row:UnlockHighlight() end
            row:Show()
        else
            row:Hide()
        end
    end
    window.empty:SetText("No arena match is saved at the moment.")
    if #matches == 0 then window.empty:Show() else window.empty:Hide() end
end

local function UpdateList()
    if window.replays then return UpdateMatches() end
    local _, count, elapsed = CenturionArenaScreen_GetState()
    FauxScrollFrame_Update(window.scroll, count, ROWS, ROW)
    local offset = FauxScrollFrame_GetOffset(window.scroll)
    for i, row in ipairs(window.rows) do
        local n = offset + i
        local seconds, title, who, mine, _, id = CenturionArenaScreen_GetItem(n)
        LayOut(row)
        if seconds then
            row.n, row.id, row.title, row.from, row.mine = n, id, title, who, mine
            if n > 1 then row.staff[1]:Enable() else row.staff[1]:Disable() end
            if n < count then row.staff[2]:Enable() else row.staff[2]:Disable() end
            row.name:SetText(format("%d. %s", n, title))
            row.who:SetText(who)
            row.length:SetText(n == 1 and elapsed > 0 and Clock(seconds - elapsed) or Clock(seconds))
            local r, g, b = 1, 1, 1
            if n == 1 then r, g, b = 1, 0.82, 0 elseif mine then r, g, b = 0.4, 1, 0.4 end
            row.name:SetTextColor(r, g, b)
            row.match = nil
            row:EnableMouse(false)
            row:UnlockHighlight()
            row:Show()
        else
            row:Hide()
        end
    end
    window.empty:SetText("Nothing yet. The first one is the cheapest.")
    if count == 0 then window.empty:Show() else window.empty:Hide() end
end

local function Look()
    found = nil
    window.asked = nil
    window.result:SetText("")
    window.note:SetText("")
    UpdatePrice()
    local text = window.address:GetText()
    if text:match("^%s*$") then return end
    window.asked = CenturionArenaScreen_Ask(text)
    window.note:SetText(window.asked and "Looking it up..." or "That is not the address of a YouTube video.")
end

-- A video, or a saved match, whose list takes the place of the queue.
local function Choose(replays)
    window.replays = replays and window.talking
    window.video:SetChecked(not window.replays)
    window.match:SetChecked(window.replays)
    window.address:SetText("")
    found = nil
    window.asked = nil
    window.wait = nil
    window.result:SetText("")
    window.note:SetText("")
    UpdatePrice()
    if window.replays then
        window.address:Hide()
        window.pick:Show()
        window.head:SetText("Saved arena matches")
        CenturionArenaScreen_AskReplays()
    else
        window.pick:Hide()
        window.head:SetText("On the screen")
        if window.talking then
            window.address:Show()
            window.address:SetFocus()
        end
    end
    FauxScrollFrame_SetOffset(window.scroll, 0)
    CenturionArenaScreenFrameScrollScrollBar:SetValue(0)
    UpdateList()
end

local function Queue()
    if not found or not found.price then return end
    window.queue:Disable()
    if found.replay then
        CenturionArenaScreen_AddReplay(found.replay, found.price)
    else
        CenturionArenaScreen_Add(found.code, found.seconds, found.price, found.title)
    end
end

local function Text(parent, font, justify, width, ...)
    local text = parent:CreateFontString(nil, "ARTWORK", font)
    text:SetPoint(...)
    text:SetWidth(width)
    text:SetHeight(14)
    text:SetJustifyH(justify)
    return text
end

local function Choice(name, text, x, replays)
    local button = CreateFrame("CheckButton", "CenturionArenaScreenFrame" .. name, window, "UIRadioButtonTemplate")
    button:SetPoint("TOPLEFT", x, -32)
    local label = button:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    label:SetPoint("LEFT", button, "RIGHT", 3, 1)
    label:SetText(text)
    button:SetHitRectInsets(0, -label:GetStringWidth() - 6, -3, -3)
    button:SetScript("OnClick", function()
        PlaySound("igMainMenuOptionCheckBoxOn")
        window.Choose(replays)
    end)
    return button
end

local function MakeWindow()
    window = CreateFrame("Frame", "CenturionArenaScreenFrame", UIParent)
    window:SetWidth(460)
    window:SetHeight(384)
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
    tinsert(UISpecialFrames, "CenturionArenaScreenFrame")

    local header = window:CreateTexture(nil, "ARTWORK")
    header:SetTexture("Interface\\DialogFrame\\UI-DialogBox-Header")
    header:SetWidth(300)
    header:SetHeight(64)
    header:SetPoint("TOP", 0, 12)
    local title = window:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    title:SetPoint("TOP", header, "TOP", 0, -14)
    title:SetText("Big Screen")
    CreateFrame("Button", nil, window, "UIPanelCloseButton"):SetPoint("TOPRIGHT", -4, -4)

    window.Choose = Choose
    window.video = Choice("Video", "YouTube video (its address)", 26, false)
    window.match = Choice("Match", "Saved arena match", 250, true)
    window.pick = Text(window, "GameFontHighlightSmall", "LEFT", 404, "TOPLEFT", 28, -53)
    window.address = CreateFrame("EditBox", "CenturionArenaScreenFrameAddress", window, "InputBoxTemplate")
    window.address:SetWidth(400)
    window.address:SetHeight(20)
    window.address:SetPoint("TOPLEFT", 32, -50)
    window.address:SetAutoFocus(false)
    window.address:SetMaxLetters(400)
    window.address:SetScript("OnTextChanged", function() window.wait = ASK_AFTER end)
    window.address:SetScript("OnEscapePressed", window.address.ClearFocus)
    window.address:SetScript("OnEnterPressed", window.address.ClearFocus)
    window.result = Text(window, "GameFontNormal", "LEFT", 404, "TOPLEFT", 28, -76)
    window.note = window:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    window.note:SetPoint("TOPLEFT", 28, -99)
    window.cost = CreateFrame("Frame", "CenturionArenaScreenFrameCost", window, "SmallMoneyFrameTemplate")
    window.cost:SetPoint("LEFT", window.note, "RIGHT", 6, 0)
    MoneyFrame_SetType(window.cost, "STATIC")
    window.queue = CreateFrame("Button", "CenturionArenaScreenFrameQueue", window, "UIPanelButtonTemplate")
    window.queue:SetWidth(100)
    window.queue:SetHeight(22)
    window.queue:SetPoint("TOPRIGHT", -26, -94)
    window.queue:SetText("Queue it")
    window.queue:SetScript("OnClick", Queue)
    window.asking = { window.video, window.match, window.address, window.result, window.note, window.queue, window.pick }
    window.where = window:CreateFontString(nil, "ARTWORK", "GameFontHighlight")
    window.where:SetPoint("TOP", 0, -64)
    window.where:SetWidth(380)
    window.where:SetText("Want to show everybody a video or an arena match? Talk to |cffffd100Flicks Reelspinner|r beside the arena master.")

    window.head = Text(window, "GameFontNormal", "LEFT", 200, "TOPLEFT", 24, -130)
    window.scroll = CreateFrame("ScrollFrame", "CenturionArenaScreenFrameScroll", window, "FauxScrollFrameTemplate")
    window.scroll:SetPoint("TOPLEFT", 24, -148)
    window.scroll:SetWidth(384)
    window.scroll:SetHeight(ROWS * ROW)
    window.scroll:SetScript("OnVerticalScroll", function(self, offset)
        FauxScrollFrame_OnVerticalScroll(self, offset, ROW, UpdateList)
    end)
    window.rows = {}
    for i = 1, ROWS do
        local row = CreateFrame("Button", nil, window)
        row:SetWidth(384)
        row:SetHeight(ROW)
        row:SetPoint("TOPLEFT", 26, -148 - (i - 1) * ROW)
        row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")
        row:SetScript("OnClick", PickMatch)
        row:SetScript("OnEnter", MatchTooltip)
        row:SetScript("OnLeave", function() GameTooltip:Hide() end)
        row.name = Text(row, "GameFontHighlightSmall", "LEFT", 240, "LEFT", 0, 0)
        row.who = Text(row, "GameFontNormalSmall", "LEFT", 96, "LEFT", 246, 0)
        row.length = Text(row, "GameFontHighlightSmall", "RIGHT", 42, "RIGHT", 0, 0)
        MakeStaffButtons(row)
        window.rows[i] = row
    end
    window.empty = window:CreateFontString(nil, "ARTWORK", "GameFontDisable")
    window.empty:SetPoint("CENTER", window.scroll, "CENTER")

    window.show = CreateFrame("CheckButton", "CenturionArenaScreenFrameShow", window, "InterfaceOptionsSmallCheckButtonTemplate")
    window.show:SetPoint("BOTTOMLEFT", 24, 40)
    CenturionArenaScreenFrameShowText:SetText("Show the screen")
    window.show:SetScript("OnClick", function(self)
        PlaySound("igMainMenuOptionCheckBoxOn")
        SetCVar("arenaScreen", self:GetChecked() and 1 or 0)
    end)
    window.volume = CreateFrame("Slider", "CenturionArenaScreenFrameVolume", window, "OptionsSliderTemplate")
    window.volume:SetWidth(170)
    window.volume:SetPoint("BOTTOMRIGHT", -40, 40)
    window.volume:SetMinMaxValues(0, 1)
    window.volume:SetValueStep(0.05)
    CenturionArenaScreenFrameVolumeText:SetText("Volume of the screen")
    CenturionArenaScreenFrameVolumeLow:SetText("0")
    CenturionArenaScreenFrameVolumeHigh:SetText("100")
    window.volume:SetScript("OnValueChanged", function(_, value) SetCVar("arenaScreenVolume", format("%.2f", value)) end)
    local hint = window:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
    hint:SetPoint("BOTTOMLEFT", 28, 20)
    hint:SetText("Played by YouTube, so it may show ads.")

    window:SetScript("OnShow", function()
        PlaySound("igCharacterInfoOpen")
        window.show:SetChecked(GetCVar("arenaScreen") ~= "0")
        window.volume:SetValue(tonumber(GetCVar("arenaScreenVolume")) or 0.5)
        window.count = nil
        window.talking = nil
        UpdateTalk()
        UpdatePrice()
    end)
    window:SetScript("OnHide", function() PlaySound("igCharacterInfoClose") end)
    window:SetScript("OnUpdate", function(self, elapsed)
        if self.wait then
            self.wait = self.wait - elapsed
            if self.wait <= 0 then
                self.wait = nil
                Look()
            end
        end
        self.look = (self.look or 0) - elapsed
        if self.look > 0 then return end
        self.look = LOOK_EVERY
        UpdateTalk()
        local code, what, seconds, title = CenturionArenaScreen_TakeAnswer()
        if code and code == self.asked then
            self.asked = nil
            if what == "ok" then
                found = { code = code, seconds = seconds, title = (title:gsub("|", "/")) }
                UpdatePrice()
            else
                window.note:SetText(FOUND[what])
            end
        end
        local _, count = CenturionArenaScreen_GetState()
        local staff = CenturionArenaScreen_IsStaff()
        if count ~= self.count or staff ~= self.staff then
            self.count, self.staff = count, staff
            UpdatePrice()
        end
        local longest = CenturionArenaScreen_GetRules()
        self.pick:SetText(CenturionArenaScreen_IsStaff() and "Pick one below. The whole match is shown." or longest > 0 and format("Pick one below. Of a longer match, the last %d minutes are shown.", longest / 60) or "")
        UpdateList()
    end)
end

local function Open()
    if not window then MakeWindow() end
    if window:IsShown() then UpdateTalk() else window:Show() end
end

local function Toggle()
    if window and window:IsShown() then
        window:Hide()
    elseif CenturionArenaScreen_GetState() then
        Open()
    else
        Error("There is no big screen near you.")
    end
end
CenturionArenaScreen_Toggle = Toggle

SLASH_CENTURIONARENASCREEN1 = "/screen"
SLASH_CENTURIONARENASCREEN2 = "/video"
SlashCmdList.CENTURIONARENASCREEN = Toggle

-- ------------------------------------------------------------------ the bar: the Context Window

local function MakeBar()
    bar = CreateFrame("Button", "CenturionContextWindow", UIParent)
    bar:SetWidth(290)
    bar:SetHeight(40)
    bar:SetPoint("TOP", 0, -16)                     -- above the window of Edit Mode, which would cover its box
    bar:SetFrameStrata("LOW")
    bar:SetClampedToScreen(true)
    bar:SetScript("OnClick", Toggle)
    bar:SetBackdrop({
        bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
        edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
        tile = true, tileSize = 16, edgeSize = 16,
        insets = { left = 4, right = 4, top = 4, bottom = 4 },
    })
    bar:SetBackdropColor(0.05, 0.05, 0.07, 0.8)
    bar:SetBackdropBorderColor(0.6, 0.5, 0.3)
    bar.title = Text(bar, "GameFontNormalSmall", "LEFT", 270, "TOPLEFT", 10, -6)
    bar.line = Text(bar, "GameFontHighlightSmall", "LEFT", 270, "BOTTOMLEFT", 10, 6)
    bar:SetScript("OnEnter", function(self)
        self:SetBackdropBorderColor(1, 0.82, 0)
        GameTooltip:SetOwner(self, "ANCHOR_BOTTOM")
        GameTooltip:SetText("Context Window", 1, 1, 1)
        GameTooltip:AddLine("What is on the big screen nearby. Click to see what comes next or to change the volume.", nil, nil, nil, 1)
        GameTooltip:AddLine("Edit Mode moves it and turns it off.", 0.5, 0.5, 0.5, 1)
        GameTooltip:Show()
    end)
    bar:SetScript("OnLeave", function(self)
        self:SetBackdropBorderColor(0.6, 0.5, 0.3)
        GameTooltip:Hide()
    end)
    bar:Hide()
end

local function UpdateBar()
    local near, count, elapsed, state = CenturionArenaScreen_GetState()
    if not near and window then window:Hide() end
    if not bar then return end
    if GetCVar("contextWindow") ~= "1" then
        bar:Hide()
        return
    end
    if arranging then                               -- there to be moved, wherever you are
        bar.title:SetText("Context Window")
        bar.line:SetText("Says what is on the big screen nearby.")
        bar:Show()
        return
    end
    if not near or GetCVar("arenaScreen") == "0" then
        bar:Hide()
        return
    end
    bar:Show()
    local seconds, title, who, _, replay = CenturionArenaScreen_GetItem(1)
    if not seconds then
        local live, _, saved = CenturionArenaScreen_GetLive()
        bar.title:SetText(live and (saved and "Replay: " or "Live: ") .. live or "Context Window")
        bar.line:SetText(live and "Click to see what comes next." or "Nothing is on. Click for more.")
        return
    end
    bar.title:SetText(replay and "Replay: " .. title or title)
    local line = format("%s / %s   from %s", Clock(math.min(elapsed, seconds)), Clock(seconds), who)
    if elapsed < 0 then
        line = format("Next, from %s", who)
    elseif replay and count == 1 then
        -- needs no browser, so nothing is wrong
    elseif not replay and state == "failed" then
        line = "YouTube does not show it to you."
    elseif not replay and state == "unavailable" then
        line = line .. "   (needs Edge WebView2)"
    elseif count > 1 then
        line = format("%s   +%d", line, count - 1)
    end
    bar.line:SetText(line)
end

local function ShowContextWindow(on)
    SetCVar("contextWindow", on and "1" or "0")
    UpdateBar()
end

-- Its box is there when it is turned off too, like those of the extra action bars: that is where it can be turned on.
local function AddToEditMode()
    if not CenturionEditMode_RegisterSystem then return end
    CenturionEditMode_RegisterSystem({
        key = "ContextWindow", name = "Context Window", frame = bar,
        required = true,                            -- has its own switch
        settings = {
            { type = "check", label = "Show the Context Window",
                Get = function() return GetCVar("contextWindow") == "1" end,
                Set = function(_, on) ShowContextWindow(on) end },
            CenturionEditMode_SIZE,
        },
        OnEditMode = function(_, on)
            arranging = on
            UpdateBar()
        end,
    })
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_LOGIN")
events:SetScript("OnEvent", function(_, event, prefix, message, channel, sender)
    if event == "PLAYER_LOGIN" then
        MakeBar()
        AddToEditMode()
        return
    end
    if prefix ~= "CCGAME" or channel ~= "WHISPER" or sender ~= UnitName("player") then return end
    if message == "SCREEN:OPEN" then
        Open()
        return
    end
    local why = message:match("^SCREEN:NO:(%a+)$")
    if why then
        Error(REFUSED[why] or REFUSED.video)
        if window then UpdatePrice() end
        return
    end
    local count = message:match("^SCREEN:SAVED:(%d+)$")
    if count then
        coming = { wanted = tonumber(count) }
        if coming.wanted == 0 then matches = {} end
        return
    end
    local n, replay, seconds, day, arena, who = message:match("^SCREEN:MATCH:(%d+):(%d+):(%d+):([^:]*):([^:]*):(.*)$")
    if n then
        if not coming or tonumber(n) ~= #coming + 1 then return end
        tinsert(coming, { replay = tonumber(replay), seconds = tonumber(seconds), day = day, arena = arena, who = (who:gsub("|", "/")) })
        if #coming == coming.wanted then matches, coming = coming, nil end
        return
    end
    local paid, inFront = message:match("^SCREEN:OK:(%d+):(%d+)$")
    if paid then
        PlaySound("LOOTWINDOWCOINSOUND")
        DEFAULT_CHAT_FRAME:AddMessage(format("Your %s is in the queue%s, %s.", found and found.replay and "replay" or "video",
            paid == "0" and "" or " for " .. GetCoinTextureString(tonumber(paid)),
            inFront == "0" and "and starts now" or format("behind %d", inFront)), 1, 0.82, 0)
        found = nil
        if window then
            window.address:SetText("")
            window.address:ClearFocus()
            window.result:SetText("")
            window.note:SetText("")
            UpdatePrice()
        end
    end
end)
local since = 0
events:SetScript("OnUpdate", function(_, elapsed)
    since = since + elapsed
    if since >= LOOK_EVERY then
        since = 0
        UpdateBar()
    end
end)

-- Options > Interface > PvP
if CenturionOptions and CenturionMatchOptionsPanel then
    local section = CenturionOptions.Section(CenturionMatchOptionsPanel, "arenaScreen", "Gurubashi Arena")
    section:CVarCheck("CenturionArenaScreenCheck", "arenaScreen", "Show the big screen",
        "The screen over the Gurubashi Arena, with players' videos and with fights. Turned off, you neither see nor hear it, and the music there keeps playing.",
        function(on) if window and window.show then window.show:SetChecked(on) end end)
end

-- Options > Interface > Display
if CenturionOptions then
    CenturionOptions.Section(InterfaceOptionsDisplayPanel, "screen"):CVarCheck("CenturionContextWindowCheck", "contextWindow", "Context Window",
        "A small window that says what is on the big screen nearby: the title, how long it has been on and who put it on. Edit Mode moves it.",
        UpdateBar)
end
