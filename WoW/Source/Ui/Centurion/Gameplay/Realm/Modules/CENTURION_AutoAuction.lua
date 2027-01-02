--=============================================================================
-- Centurion Auto Auction
--
-- Posts the gear out of your bags without you naming a price, because the price
-- is worked out for you.
--
-- Green, blue and epic EQUIPMENT only. An equip slot is what separates a green
-- sword from a green recipe, and the quality floor throws out the grey trash, so
-- between them the ore, the cloth, the reagents, the recipes and the vendor junk
-- are all left where they are. Both ends are settings (/aa gear, /aa quality) if
-- a realm wants the whole bag posted instead.
--
-- Two ways to arrive at a price, and the second wins whenever it can:
--
--   1. A multiple of the deposit. The deposit is the only number the client
--      already knows about an item's worth before anyone has listed it -
--      CalculateAuctionDeposit() reads it straight off the lot sitting in the
--      sell slot - so it is what the price is built from. Ten times deposit for
--      the buyout, five for the opening bid, by default.
--
--   2. An undercut. With the flag on, the addon searches the auction house for
--      the item first and prices a fixed number of COPPER under the cheapest
--      listing instead. Flat rather than a percentage on purpose: a percentage
--      takes a slice of an ever smaller number every pass and walks the whole
--      market down to the vendor floor, where a fixed step just moves the price
--      down by that much. This overrides rule 1, and only while there is
--      something to undercut: an item nobody else is selling falls back to the
--      deposit multiple.
--
-- Prices are compared PER ITEM, never per lot, so a stack of twenty never reads
-- as expensive next to a single one.
--
--   /aa            settings
--   /aa sell       post the bags
--   /aa undercut   the flag
--=============================================================================

local ADDON_NAME    = "CENTURION_AutoAuction"
local MAX_MONEY     = 2147483646        -- the server's own ceiling on a price
local PAGE_SIZE     = 50                -- auction results per query page
local TICK          = 0.05              -- seconds between steps, and so between two posts
local MAX_IN_FLIGHT = 10                -- posts sent and not yet seen to land
local POST_TIMEOUT  = 4.0               -- seconds to wait for a post to land
local OVERTAKEN     = 0.3               -- seconds a post may lag behind one sent after it
local SETTLE_TIME   = 1.5               -- quiet seconds after which every deposit has been taken
local QUERY_TIMEOUT = 10.0              -- seconds to wait for a search to answer
local MAX_FAILURES  = 3                 -- consecutive failures before giving up

-- Equipment is anything with an equip slot, which is exactly what separates a
-- green sword from a green recipe - except for containers, which have one and
-- are not what anybody means by gear.
local EXCLUDED_EQUIP_SLOTS = {
    ["INVTYPE_BAG"]       = true,
    ["INVTYPE_QUIVER"]    = true,
    ["INVTYPE_NON_EQUIP"] = true,
}

-- Rarities the filter offers. Artifact (6) exists in the client and on nothing a
-- player will ever hold, so the list stops at Legendary.
local MAX_QUALITY = 5

-- What people actually type. Colours are in here because that is how everyone
-- talks about rarity - "stop selling my blues" long before "stop selling rare".
local QUALITY_WORDS = {
    ["0"] = 0, ["poor"] = 0, ["junk"] = 0, ["grey"] = 0, ["gray"] = 0,
    ["1"] = 1, ["common"] = 1, ["white"] = 1,
    ["2"] = 2, ["uncommon"] = 2, ["green"] = 2,
    ["3"] = 3, ["rare"] = 3, ["blue"] = 3,
    ["4"] = 4, ["epic"] = 4, ["purple"] = 4,
    ["5"] = 5, ["legendary"] = 5, ["orange"] = 5,
}

-- Duration is an index, not a number of hours: 1 = 12h, 2 = 24h, 3 = 48h. Both
-- CalculateAuctionDeposit and StartAuction take it in that form.
local DURATION_HOURS   = { [1] = 12, [2] = 24, [3] = 48 }
local DURATION_INDEX   = { [12] = 1, [24] = 2, [48] = 3 }
-- What the deposit is multiplied by at each duration, for normalising it back
-- to the twelve hour figure.
local DURATION_BLOCKS  = { [1] = 1,  [2] = 2,  [3] = 4 }

local defaults = {
    buyoutMult    = 10,     -- buyout = this x deposit
    bidMult       = 5,      -- opening bid = this x deposit
    duration      = 1,      -- 1 = 12h, 2 = 24h, 3 = 48h
    normalize     = false,  -- price off the 12h deposit whatever the duration
    minDeposit    = 100,    -- deposit floor the multiple is taken from, in copper
    minBuyout     = 1,      -- copper floor on the finished asking price

    gearOnly      = true,   -- only things you can wear or wield

    -- One switch per rarity rather than a floor and a ceiling. "Greens and
    -- epics but not blues" is a real thing to want - you are still gearing in
    -- that slot - and a range cannot say it.
    qualities     = { [0] = false, [1] = false, [2] = true,
                      [3] = true,  [4] = true,  [5] = false },

    undercut      = false,  -- THE FLAG: price against the market, not the deposit
    -- Undercutting is a FLAT amount of copper, not a percentage. A percentage
    -- walks the market down geometrically - each pass takes a slice of an
    -- ever smaller number - where a fixed step just moves the price down by
    -- that much. It is the same rule the bots undercut by. The percentage is
    -- kept at zero rather than removed so an existing setting still works.
    undercutPct   = 0,      -- percent off the cheapest listing, per item
    undercutFlat  = 1,      -- COPPER off the cheapest listing, per item
    undercutBid   = 80,     -- opening bid as a percent of an undercut buyout
    undercutFloor = 1,      -- never undercut below this multiple of the deposit
    maxPages      = 3,      -- search pages to read per item when undercutting

    auto          = false,  -- start a run as soon as the auction house opens
    panel         = true,   -- show the little window at the auction house
    verbose       = true,   -- one chat line per listing

    skip          = {},     -- [itemId] = item name, never posted
    point         = nil,    -- where the panel was dragged to
}

local db                                -- SavedVariables, filled in on load
local playerName
local atAH          = false             -- between AUCTION_HOUSE_SHOW and _CLOSED

-- Run state -----------------------------------------------------------------
-- Posting and searching run side by side, and neither waits for the other: the
-- next lot goes out while the last ones are still on their way, and with the
-- undercut flag on the next price is looked up in the meantime.
local running       = false
local stopping      = nil               -- why the run is ending, while the last posts land
local timer         = 0
local filterText    = nil
local posted        = 0
local skipped       = 0
local failures      = 0
local failedIds     = {}                -- item ids that would not post this run
local priceCache    = {}                -- [itemId] = cheapest rival per item, 0 = none
local inFlight      = {}                -- lots sent and not seen to land yet, oldest first
local lastLanded    = 0                 -- when a post last landed or was refused
local owed          = 0                 -- deposits sent that the purse does not show yet
local lastMoney     = 0
local shortOf       = false             -- the purse may not cover the next deposit
local queryItemId   = nil               -- the item being searched for, nil = no search
local queryDeadline = 0
local queryName     = nil
local queryPage     = 0
local queryBest     = nil
local queryWaiting  = false
local warnedDeposit = false

-- Two frames on purpose. The driver is parentless and never hidden, because a
-- hidden frame gets no OnUpdate and the run would stall the moment somebody
-- turned the panel off or hid the interface.
local frame                             -- driver: events and the ticker
local panel                             -- the little window at the auction house
local statusText, ruleText, sellButton, undercutBox, buyoutBox, bidBox
local undercutFlatBox, undercutPctBox
local scopeCaption
local qualityBoxes = {}                 -- [quality index] = its checkbox

--=============================================================================
-- Small helpers
--=============================================================================

local function Print(msg)
    DEFAULT_CHAT_FRAME:AddMessage("|cff33ff99Auto Auction|r: " .. tostring(msg))
end

local function FormatMoney(copper)
    copper = math.floor(tonumber(copper) or 0)

    local gold   = math.floor(copper / 10000)
    local silver = math.floor((copper % 10000) / 100)
    local rest   = copper % 100
    local text   = ""

    if gold > 0 then
        text = gold .. "g"
    end
    if silver > 0 then
        text = (text ~= "" and (text .. " ") or "") .. silver .. "s"
    end
    if rest > 0 or text == "" then
        text = (text ~= "" and (text .. " ") or "") .. rest .. "c"
    end

    return text
end

-- Multipliers are shown without a pointless ".0" on the whole numbers most of
-- them are.
local function NumText(n)
    n = tonumber(n) or 0
    if n == math.floor(n) then
        return tostring(math.floor(n))
    end
    return tostring(n)
end

local function QualityName(index)
    local name = _G["ITEM_QUALITY" .. index .. "_DESC"] or tostring(index)
    local color = ITEM_QUALITY_COLORS[index]
    return (color and color.hex or "") .. name .. "|r"
end

-- Is anything at all switched on to sell?
local function AnyQuality()
    for index = 0, MAX_QUALITY do
        if db.qualities[index] then
            return true
        end
    end

    return false
end

-- One line saying what a run will touch, e.g. "Uncommon to Epic gear", or
-- "Uncommon, Epic gear" once the set stops being a straight run.
local function ScopeText()
    local names = {}
    local first, last, contiguous = nil, nil, true

    for index = 0, MAX_QUALITY do
        if db.qualities[index] then
            table.insert(names, QualityName(index))

            if not first then
                first = index
            end
            if last and index ~= last + 1 then
                contiguous = false
            end
            last = index
        end
    end

    if #names == 0 then
        return "|cffff2020nothing|r - every rarity is switched off"
    end

    local what = db.gearOnly and " gear" or " items"

    -- A run of three or more reads better as a range than as a list.
    if contiguous and (last - first) >= 2 then
        return QualityName(first) .. " to " .. QualityName(last) .. what
    end

    return table.concat(names, ", ") .. what
end

-- "5g", "50s", "250c" or a bare number of copper.
local function ParseMoney(text)
    if not text then
        return nil
    end

    local amount, suffix = string.match(string.lower(text), "^(%d+%.?%d*)%s*([gsc]?)$")
    if not amount then
        return nil
    end

    amount = tonumber(amount)
    if not amount then
        return nil
    end

    if suffix == "g" then
        return math.floor(amount * 10000)
    elseif suffix == "s" then
        return math.floor(amount * 100)
    end

    return math.floor(amount)
end

local function ItemIdFromLink(link)
    if not link then
        return nil
    end

    local id = string.match(link, "item:(%d+)")
    return id and tonumber(id) or nil
end

-- Tracked from the events rather than read off AuctionFrame: the frame belongs
-- to Blizzard_AuctionUI, which is load-on-demand and may not exist yet.
local function AtAuctionHouse()
    return atAH
end

--=============================================================================
-- What may be sold
--
-- The client cannot see everything the server checks, so this errs towards
-- leaving an item alone. Anything that slips through is refused by the server
-- and the run just moves on to the next lot.
--=============================================================================

local scanTip = CreateFrame("GameTooltip", "CenturionAutoAuctionScanTip", nil, "GameTooltipTemplate")
scanTip:SetOwner(UIParent, "ANCHOR_NONE")

-- An item id counted as skipped once, and never looked at again this run.
local function MarkSkipped(id)
    if not failedIds[id] then
        failedIds[id] = true
        skipped = skipped + 1
    end
end

local function IsUnsellable(bag, slot)
    scanTip:SetOwner(UIParent, "ANCHOR_NONE")
    scanTip:ClearLines()
    scanTip:SetBagItem(bag, slot)

    for i = 1, scanTip:NumLines() do
        local line = _G["CenturionAutoAuctionScanTipTextLeft" .. i]
        local text = line and line:GetText()

        if text then
            -- Soulbound and conjured items cannot be auctioned at all. An item
            -- reading "Binds when picked up" while sitting in your bag has
            -- already bound, whatever the tooltip calls it.
            if text == ITEM_SOULBOUND
                or text == ITEM_BIND_ON_PICKUP
                or text == ITEM_CONJURED
                or text == ITEM_BIND_QUEST then
                return true
            end
        end
    end

    return false
end

local function IsInFlight(bag, slot)
    for _, lot in ipairs(inFlight) do
        if lot.bag == bag and lot.slot == slot then
            return true
        end
    end

    return false
end

-- The next lot worth posting, scanned fresh each time: the bags change under a
-- run, so a list built up front goes stale immediately. A lot already sent sits
-- in its slot until the server answers, and is passed over until then.
--
-- priced = true finds a lot whose price is known, false one still to look up,
-- nil either.
local function NextCandidate(priced)
    for bag = 0, NUM_BAG_SLOTS do
        local slots = GetContainerNumSlots(bag) or 0

        for slot = 1, slots do
            local _, count, locked = GetContainerItemInfo(bag, slot)
            local link = GetContainerItemLink(bag, slot)
            local id   = ItemIdFromLink(link)

            if link and id and not locked and not IsInFlight(bag, slot) then
                local name, _, quality, _, _, _, _, _, equipSlot = GetItemInfo(link)

                local eligible = name ~= nil
                    and not db.skip[id]
                    and not failedIds[id]
                    and (priced == nil or priced == (priceCache[id] ~= nil))

                if eligible and filterText then
                    eligible = string.find(string.lower(name), filterText, 1, true) ~= nil
                end

                -- Gear and quality first, before the tooltip read below: this is
                -- what throws out the grey vendor trash, the ore, the recipes and
                -- the reagents, and it costs two comparisons to do it.
                if eligible and db.gearOnly then
                    eligible = equipSlot ~= nil and equipSlot ~= ""
                        and not EXCLUDED_EQUIP_SLOTS[equipSlot]
                end

                if eligible then
                    eligible = quality ~= nil and db.qualities[quality] == true
                end

                -- Marked by id so the tooltip is read once per item, not once
                -- per item per pass - the bags are rescanned after every post.
                if eligible and IsUnsellable(bag, slot) then
                    MarkSkipped(id)
                    eligible = false
                end

                if eligible then
                    -- The link spells the name out in full, "of the Monkey"
                    -- and all, which is what the market lists it under.
                    return { bag = bag, slot = slot, link = link, id = id,
                             name = string.match(link, "%[(.-)%]") or name, count = count or 1 }
                end
            end
        end
    end

    return nil
end

--=============================================================================
-- Pricing
--=============================================================================

-- Returns buyout, opening bid, and whether the market decided it.
local function ComputePrices(deposit, count, itemId)
    local basis = deposit or 0

    -- The deposit already scales with how long the lot is up - twice for a day,
    -- four times for two days - so a straight multiple would charge four times
    -- as much for the same item purely because you picked the longest listing.
    if db.normalize then
        basis = math.floor(basis / (DURATION_BLOCKS[db.duration] or 1))
    end

    if basis < db.minDeposit then
        basis = db.minDeposit
    end

    local buyout, bid, undercut

    -- Rule 2 first, because when it applies it overrides rule 1 outright.
    local rival = db.undercut and priceCache[itemId] or nil
    if rival and rival > 0 then
        local perItem = rival * (100 - db.undercutPct) / 100 - db.undercutFlat
        if perItem < 1 then
            perItem = 1
        end

        buyout = math.floor(perItem * count)

        -- Never undercut below what the lot cost to post. The point is to win
        -- the sale, not to race the market to one copper and lose the deposit
        -- on every listing.
        local floorPrice = math.floor(basis * db.undercutFloor)
        if buyout < floorPrice then
            buyout = floorPrice
        end

        -- The opening bid tracks the asking price here rather than the deposit:
        -- the whole point of an undercut is that the market decides the worth.
        bid = math.floor(buyout * db.undercutBid / 100)
        undercut = true
    else
        buyout = math.floor(basis * db.buyoutMult)
        bid    = math.floor(basis * db.bidMult)
        undercut = false
    end

    if buyout < db.minBuyout then buyout = db.minBuyout end
    if buyout > MAX_MONEY   then buyout = MAX_MONEY end

    -- An opening bid above the buyout would let the first bidder pay more than
    -- the asking price, and a zero one is not a legal listing.
    if bid < 1      then bid = 1 end
    if bid > buyout then bid = buyout end

    return buyout, bid, undercut
end

--=============================================================================
-- Market search, for the undercut flag
--=============================================================================

local function SendQuery()
    if not CanSendAuctionQuery() then
        return false
    end

    SortAuctionClearSort("list")
    QueryAuctionItems(queryName, "", "", nil, 0, 0, queryPage, nil, nil)
    queryWaiting = true

    return true
end

local function FinishQuery()
    priceCache[queryItemId] = queryBest or 0
    queryItemId  = nil
    queryWaiting = false
end

local function OnAuctionListUpdate()
    if not queryItemId or not queryWaiting then
        return
    end

    queryWaiting = false

    local numBatch, total = GetNumAuctionItems("list")
    numBatch = numBatch or 0
    total    = total or 0

    for i = 1, numBatch do
        local name, _, count, _, _, _, _, _, buyoutPrice, _, _, owner = GetAuctionItemInfo("list", i)

        -- Searching by name is a substring match, so only an exact name is this
        -- item. A lot with no buyout has no asking price to undercut, and one of
        -- your own is not competition - undercutting yourself walks your own
        -- price down every time you repost.
        if name == queryName and buyoutPrice and buyoutPrice > 0 and count and count > 0
            and owner ~= playerName then

            local perItem = math.floor(buyoutPrice / count)
            if perItem > 0 and (not queryBest or perItem < queryBest) then
                queryBest = perItem
            end
        end
    end

    if ((queryPage + 1) * PAGE_SIZE) < total and (queryPage + 1) < db.maxPages then
        queryPage = queryPage + 1
        queryDeadline = GetTime() + QUERY_TIMEOUT
    else
        FinishQuery()
    end
end

-- Keeps one search going for as long as something has no price yet. One answer
-- does for every lot of that item in this run.
local function StepQuery()
    if not queryItemId then
        local lot = NextCandidate(false)
        if not lot then
            return
        end

        queryItemId   = lot.id
        queryName     = lot.name
        queryPage     = 0
        queryBest     = nil
        queryWaiting  = false
        queryDeadline = GetTime() + QUERY_TIMEOUT
    end

    if not queryWaiting and SendQuery() then
        queryDeadline = GetTime() + QUERY_TIMEOUT
    elseif GetTime() > queryDeadline then
        -- The search never answered, or could never be sent. Fall back to the
        -- deposit multiple rather than stalling the whole run on one item.
        queryBest = nil
        FinishQuery()
    end
end

--=============================================================================
-- The run
--=============================================================================

local function UpdateStatus(text)
    if statusText then
        statusText:SetText(text or "")
    end
end

-- Pushes the settings out to the panel. Called after anything changes one,
-- whether that was a slash command or the panel itself, so the two can never
-- disagree. A box the player is currently typing into is left alone.
local function UpdateRule()
    if buyoutBox and not buyoutBox:HasFocus() then
        buyoutBox:SetText(NumText(db.buyoutMult))
    end

    if bidBox and not bidBox:HasFocus() then
        bidBox:SetText(NumText(db.bidMult))
    end

    if undercutFlatBox and not undercutFlatBox:HasFocus() then
        undercutFlatBox:SetText(NumText(db.undercutFlat))
    end

    if undercutPctBox and not undercutPctBox:HasFocus() then
        undercutPctBox:SetText(NumText(db.undercutPct))
    end

    if undercutBox then
        undercutBox:SetChecked(db.undercut)
    end

    for index = 0, MAX_QUALITY do
        if qualityBoxes[index] then
            qualityBoxes[index]:SetChecked(db.qualities[index] and true or false)
        end
    end

    -- The caption carries the gear switch, which has no box of its own: the
    -- ticks say which rarities, this says whether they have to be wearable.
    if scopeCaption then
        scopeCaption:SetText(db.gearOnly and "Sell which gear" or "Sell which items")
    end

    if not ruleText then
        return
    end

    -- Pricing only. What gets sold is the row of ticks above, and repeating it
    -- here made a line long enough to wrap into the Sell button.
    if db.undercut then
        -- Both cuts are shown, flat first, because a price that is not simply
        -- "lowest minus N" has to say so rather than looking wrong. Reading
        -- "1c + 5%" is how the leftover 5% from the old default got noticed.
        local by = FormatMoney(db.undercutFlat)
        if db.undercutPct > 0 then
            by = by .. " + " .. db.undercutPct .. "%"
        end

        if db.undercutFlat == 0 and db.undercutPct == 0 then
            ruleText:SetText("|cff888888Matching the lowest listing|r")
        else
            ruleText:SetText("|cff888888Undercutting by|r " .. by .. " |cff888888per item|r")
        end
    else
        ruleText:SetText("|cff888888Priced from the deposit|r")
    end
end

local function FinishRun(reason)
    running     = false
    stopping    = nil
    queryItemId = nil
    filterText  = nil

    if sellButton then
        sellButton:SetText("Sell Bags")
    end

    local summary = "posted " .. posted
    if skipped > 0 then
        summary = summary .. ", skipped " .. skipped
    end

    UpdateStatus(reason and (reason .. " - " .. summary) or summary)
    Print((reason and (reason .. ". ") or "Finished. ") .. "Posted " .. posted ..
          " auction" .. (posted == 1 and "" or "s") ..
          (skipped > 0 and (", skipped " .. skipped .. " item" .. (skipped == 1 and "" or "s")) or "") .. ".")
end

-- The last posts are already with the server, so the run ends once they have
-- landed: counting before that would report fewer auctions than went up.
local function StopRun(reason)
    if #inFlight == 0 then
        FinishRun(reason)
    elseif not stopping then
        stopping = reason
    end
end

local function ClearSellSlot()
    if GetAuctionSellItemInfo() then
        ClickAuctionSellItemButton()
        ClearCursor()
    end
end

-- Puts a lot in the sell slot. Everything here happens in the client, so the
-- slot can be read straight away; an item it will not take (damaged, charges
-- used, a bag with something in it) leaves the slot empty.
local function PlaceLot(lot)
    ClearSellSlot()
    ClearCursor()
    PickupContainerItem(lot.bag, lot.slot)

    if GetCursorInfo() == "item" then
        ClickAuctionSellItemButton()
    end
    ClearCursor()

    return GetAuctionSellItemInfo() ~= nil
end

local function AnnouncePosted(lot)
    if not db.verbose then
        return
    end

    local how
    if lot.undercut then
        how = "undercutting " .. FormatMoney(lot.rival) .. " each"
    else
        how = NumText(db.buyoutMult) .. "x deposit"
    end

    Print(lot.link .. " x" .. lot.posted .. " at " .. FormatMoney(lot.buyout) ..
          " |cff888888(bid " .. FormatMoney(lot.bid) .. ", " .. how .. ")|r")
end

local function ShowProgress()
    local text = "Posted " .. posted
    if skipped > 0 then
        text = text .. ", skipped " .. skipped
    end
    if queryItemId then
        text = text .. " - checking prices"
    end

    UpdateStatus(text)
end

-- Which of the lots on their way have landed, and which never will.
--
-- An empty sell slot is NOT proof the auction was created: it empties the
-- moment the post is sent, and a refused lot simply stays in the bag. What
-- proves a post is the ITEM BEING GONE from its slot. Checked by id rather than
-- by "is anything there", so a slot something else has since fallen into cannot
-- read as a refusal.
--
-- The server answers in the order it was asked, so a lot still in its slot after
-- a later one has gone was refused, and there is no need to wait out the clock.
local function SettlePosts()
    local now = GetTime()
    local overtaken = false

    for index = #inFlight, 1, -1 do
        local lot = inFlight[index]

        if ItemIdFromLink(GetContainerItemLink(lot.bag, lot.slot)) ~= lot.id then
            lot.landed = true
            overtaken = true
        elseif overtaken and not lot.overtakenAt then
            lot.overtakenAt = now
        end
    end

    local waiting = {}
    for _, lot in ipairs(inFlight) do
        if lot.landed then
            posted     = posted + 1
            failures   = 0
            lastLanded = now
            AnnouncePosted(lot)
        elseif now > lot.deadline or (lot.overtakenAt and now - lot.overtakenAt > OVERTAKEN) then
            MarkSkipped(lot.id)
            failures   = failures + 1
            lastLanded = now
            owed       = math.max(0, owed - lot.deposit)
        else
            table.insert(waiting, lot)
        end
    end
    inFlight = waiting
end

-- Deposits are taken a moment after the posts, several at once, so the purse
-- alone says too much while a run is going. What has been sent and not yet
-- taken is held against it.
local function SpendableMoney()
    local money = GetMoney()
    if money < lastMoney then
        owed = math.max(0, owed - (lastMoney - money))
    end
    lastMoney = money

    return money - owed
end

-- Sends the next lot. False once there is nothing left to send.
local function StepPost()
    if #inFlight >= MAX_IN_FLIGHT then
        return true
    end

    -- Short of gold: everything sent has to be charged before that is certain.
    if shortOf then
        if #inFlight > 0 or GetTime() - lastLanded <= SETTLE_TIME then
            return true
        end

        shortOf = false
        owed    = 0
    end

    -- Undercutting needs to know what the item is already going for first.
    local priced
    if db.undercut then
        priced = true
    end

    local lot = NextCandidate(priced)
    if not lot then
        return false
    end

    if not PlaceLot(lot) then
        MarkSkipped(lot.id)
        return true
    end

    local _, _, slotCount = GetAuctionSellItemInfo()
    local deposit = CalculateAuctionDeposit(db.duration) or 0

    -- Stop before the purse is empty, not after.
    --
    -- The deposit is charged per lot, so a long run spends money the whole way
    -- down and the last few posts are the ones that cannot be paid for. Ending
    -- the run here is the honest answer: the alternative is to keep trying, be
    -- refused, and skip item after item for a reason that has nothing to do
    -- with the items.
    if deposit > 0 and SpendableMoney() < deposit then
        ClearSellSlot()

        if GetMoney() < deposit then
            StopRun("Out of gold for the deposit (" .. FormatMoney(deposit) .. " needed)")
        else
            shortOf = true
        end
        return true
    end

    if deposit == 0 and not warnedDeposit then
        warnedDeposit = true
        Print("|cffff8800This realm charges no deposit|r, so prices fall back to the " ..
              FormatMoney(db.minDeposit) .. " floor (/aa mindeposit). Undercutting is unaffected.")
    end

    slotCount = slotCount or lot.count
    lot.buyout, lot.bid, lot.undercut = ComputePrices(deposit, slotCount, lot.id)
    lot.rival    = priceCache[lot.id] or 0
    lot.posted   = slotCount
    lot.deposit  = deposit
    lot.deadline = GetTime() + POST_TIMEOUT

    StartAuction(lot.bid, lot.buyout, db.duration, slotCount, 1)

    -- Sending empties the slot. Still full means the client would not send it.
    if GetAuctionSellItemInfo() then
        ClearSellSlot()
        MarkSkipped(lot.id)
        return true
    end

    owed = owed + deposit
    table.insert(inFlight, lot)
    return true
end

local function Step()
    SettlePosts()

    if stopping then
        if #inFlight == 0 then
            FinishRun(stopping)
        end
        return
    end

    if failures >= MAX_FAILURES then
        StopRun("Stopped: " .. failures .. " listings in a row were refused")
        return
    end

    if db.undercut then
        StepQuery()
    else
        queryItemId = nil
    end

    local more = StepPost()
    if not running or stopping then
        return
    end

    if not more and not queryItemId and #inFlight == 0 and not NextCandidate(nil) then
        StopRun(nil)
        return
    end

    ShowProgress()
end

local function StartRun(filter)
    if running then
        StopRun("Stopped")
        return
    end

    if not AtAuctionHouse() then
        Print("Open an auctioneer first.")
        return
    end

    -- Say so rather than walking the bags and reporting nothing found, which
    -- looks like a broken addon instead of a filter switched off.
    if not AnyQuality() then
        Print("Every rarity is switched off - tick one, or |cffffff00/aa rarity green on|r.")
        return
    end

    filterText = filter and string.lower(filter) or nil
    posted     = 0
    skipped    = 0
    failures   = 0
    failedIds  = {}
    priceCache = {}
    inFlight   = {}
    lastLanded = 0
    owed       = 0
    lastMoney  = GetMoney()
    shortOf    = false
    running    = true
    stopping   = nil
    timer      = 0

    queryItemId  = nil
    queryWaiting = false

    if sellButton then
        sellButton:SetText("Stop")
    end

    Print("Selling " .. ScopeText() .. (filterText and (" matching '" .. filter .. "'") or "") ..
          " - " .. (db.undercut and "undercutting" or (NumText(db.buyoutMult) .. "x deposit")) ..
          ", " .. (DURATION_HOURS[db.duration] or 12) .. "h listings.")

    -- The first step runs from this click, which is a hardware event; the rest
    -- follow from the ticker.
    Step()
end

--=============================================================================
-- Panel
--=============================================================================

local function BuildPanel()
    panel = CreateFrame("Frame", "CenturionAutoAuctionPanel", UIParent)
    -- Wide enough that the longest suffix ("copper under the lowest") clears the
    -- frame border with room to spare; it used to run out through the edge.
    panel:SetWidth(292)
    panel:SetHeight(312)
    panel:SetBackdrop({
        bgFile   = "Interface\\DialogFrame\\UI-DialogBox-Background",
        edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
        tile = true, tileSize = 32, edgeSize = 32,
        insets = { left = 11, right = 12, top = 12, bottom = 11 },
    })
    panel:SetMovable(true)
    panel:EnableMouse(true)
    panel:RegisterForDrag("LeftButton")
    panel:SetScript("OnDragStart", function(self) self:StartMoving() end)
    panel:SetScript("OnDragStop", function(self)
        self:StopMovingOrSizing()
        local point, _, relPoint, x, y = self:GetPoint()
        db.point = { point, relPoint, x, y }
    end)

    local title = panel:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    title:SetPoint("TOP", 0, -14)
    title:SetText("Auto Auction")

    -- One numeric field per multiplier. Committed on enter or on losing focus,
    -- reverted on escape, and rejected outright if it is not a positive number -
    -- a zero or a stray letter here would post the whole run at one copper.
    -- allowZero: the undercut amount is legitimately zero (match the lowest
    -- price rather than beat it), where a multiplier of zero would post the
    -- whole run at one copper.
    -- maxValue: a ceiling for the ones that have a real one. A percentage over
    -- a hundred would price the lot below nothing, and the arithmetic downstream
    -- would quietly floor it at a copper rather than say so.
    local function MakeNumberBox(key, label, yOffset, suffixText, allowZero, maxValue)
        local caption = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        caption:SetPoint("TOPLEFT", 20, yOffset - 4)
        caption:SetText(label)

        local box = CreateFrame("EditBox", "CenturionAutoAuction" .. key, panel, "InputBoxTemplate")
        box:SetWidth(46)
        box:SetHeight(18)
        box:SetPoint("TOPLEFT", 82, yOffset)
        box:SetAutoFocus(false)
        box:SetMaxLetters(7)
        box:SetJustifyH("RIGHT")

        local suffix = panel:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
        suffix:SetPoint("LEFT", box, "RIGHT", 8, 0)
        suffix:SetText(suffixText)

        local function Commit()
            local value = tonumber(box:GetText())
            if value and (value > 0 or (allowZero and value == 0)) then
                if maxValue and value > maxValue then
                    value = maxValue
                end

                db[key] = value
                -- The cache holds prices worked out under the OLD undercut, so
                -- it has to go or the next run posts at yesterday's number.
                if allowZero then
                    priceCache = {}
                end
            end

            box:ClearFocus()
            UpdateRule()             -- writes the stored value back into the box
        end

        box:SetScript("OnEnterPressed", Commit)
        box:SetScript("OnEditFocusLost", Commit)
        box:SetScript("OnEscapePressed", function()
            box:SetText(NumText(db[key]))
            box:ClearFocus()
        end)

        return box
    end

    buyoutBox = MakeNumberBox("buyoutMult", "Buyout", -38, "x the deposit")
    bidBox    = MakeNumberBox("bidMult",    "Bid",    -62, "x the deposit")

    undercutBox = CreateFrame("CheckButton", "CenturionAutoAuctionUndercut", panel, "UICheckButtonTemplate")
    undercutBox:SetWidth(24)
    undercutBox:SetHeight(24)
    undercutBox:SetPoint("TOPLEFT", 18, -88)

    local boxLabel = _G["CenturionAutoAuctionUndercutText"]
    if boxLabel then
        boxLabel:SetFontObject(GameFontHighlightSmall)
        boxLabel:SetText("Undercut the market")
    end

    undercutBox:SetScript("OnClick", function(self)
        db.undercut = self:GetChecked() and true or false
        priceCache = {}
        UpdateRule()
    end)

    -- Two ways to cut, and they stack: the percentage comes off the lowest
    -- price first, then the flat step comes off what is left.
    --
    -- Flat is the one that ships switched on, because a percentage walks the
    -- market down geometrically - every pass takes a slice of an ever smaller
    -- number, so prices slide toward the vendor floor - where a fixed step just
    -- moves the price down by that much, which is the rule the bots undercut by.
    -- The percentage is here for the other half of the problem: a copper off a
    -- two hundred gold sword is not an undercut anybody will notice.
    undercutFlatBox = MakeNumberBox("undercutFlat", "Flat",    -112,
        "copper under the lowest", true)
    undercutPctBox  = MakeNumberBox("undercutPct",  "Percent", -136,
        "% under the lowest", true, 100)

    -- One tick per rarity, in two columns of three: the junk on the left, the
    -- gear worth money on the right, each in its own colour so the row you want
    -- is found by colour rather than by reading.
    scopeCaption = panel:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    scopeCaption:SetPoint("TOPLEFT", 20, -164)

    for index = 0, MAX_QUALITY do
        local column = (index >= 3) and 1 or 0
        local row    = index - column * 3

        local box = CreateFrame("CheckButton", "CenturionAutoAuctionQuality" .. index,
            panel, "UICheckButtonTemplate")
        box:SetWidth(20)
        box:SetHeight(20)
        box:SetPoint("TOPLEFT", 24 + column * 130, -182 - row * 22)

        local label = _G["CenturionAutoAuctionQuality" .. index .. "Text"]
        if label then
            label:SetFontObject(GameFontHighlightSmall)
            label:SetText(QualityName(index))
        end

        box:SetScript("OnClick", function(self)
            db.qualities[index] = self:GetChecked() and true or false
            UpdateRule()
        end)

        qualityBoxes[index] = box
    end

    ruleText = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    ruleText:SetPoint("TOPLEFT", 22, -254)
    ruleText:SetPoint("TOPRIGHT", -16, -254)
    ruleText:SetJustifyH("LEFT")

    sellButton = CreateFrame("Button", nil, panel, "UIPanelButtonTemplate")
    sellButton:SetWidth(96)
    sellButton:SetHeight(22)
    sellButton:SetPoint("BOTTOMLEFT", 18, 16)
    sellButton:SetText("Sell Bags")
    sellButton:SetScript("OnClick", function() StartRun(nil) end)

    statusText = panel:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    statusText:SetPoint("BOTTOMRIGHT", -16, 22)
    statusText:SetPoint("BOTTOMLEFT", 124, 22)
    statusText:SetJustifyH("RIGHT")

    if db.point then
        panel:SetPoint(db.point[1], UIParent, db.point[2], db.point[3], db.point[4])
    else
        panel:SetPoint("CENTER", UIParent, "CENTER", 300, 0)
    end

    panel:Hide()
end

--=============================================================================
-- Slash commands
--=============================================================================

local function ShowSettings()
    Print("selling " .. ScopeText())
    Print("buyout |cffffff00" .. NumText(db.buyoutMult) .. "x|r deposit, bid |cffffff00" .. NumText(db.bidMult) ..
          "x|r deposit, listings |cffffff00" .. (DURATION_HOURS[db.duration] or 12) .. "h|r" ..
          (db.normalize and " |cff888888(normalised)|r" or ""))

    if db.undercut then
        Print("undercut |cff00ff00ON|r - |cffffff00" .. db.undercutPct .. "%|r" ..
              (db.undercutFlat > 0 and (" + |cffffff00" .. FormatMoney(db.undercutFlat) .. "|r") or "") ..
              " per item, bid |cffffff00" .. db.undercutBid .. "%|r of buyout, floor |cffffff00" ..
              db.undercutFloor .. "x|r deposit")
    else
        Print("undercut |cffff0000OFF|r - |cffffff00" .. db.undercutPct .. "%|r" ..
              (db.undercutFlat > 0 and (" + " .. FormatMoney(db.undercutFlat)) or "") .. " when switched on")
    end

    local n = 0
    for _ in pairs(db.skip) do n = n + 1 end
    Print("auto-start " .. (db.auto and "|cff00ff00on|r" or "|cffff0000off|r") ..
          ", minimum buyout " .. FormatMoney(db.minBuyout) ..
          ", skip list " .. n .. " item" .. (n == 1 and "" or "s"))
end

-- Note for anyone editing these: a bare "|" starts an escape sequence in a chat
-- string, so option lists are written with slashes, never "on|off".
local function ShowHelp()
    Print("|cffffff00/aa sell [text]|r post the bags (optionally only names containing text)")
    Print("|cffffff00/aa stop|r   |cffffff00/aa buyout <n>|r   |cffffff00/aa bid <n>|r   (multiples of the deposit)")
    Print("|cffffff00/aa undercut on / off|r   |cffffff00/aa undercut <n>%|r   |cffffff00/aa undercut <n>g|r   (per item)")
    Print("|cffffff00/aa undercutbid <n>|r   |cffffff00/aa floor <n>|r   |cffffff00/aa duration 12 / 24 / 48|r   |cffffff00/aa normalize on / off|r")
    Print("|cffffff00/aa gear on / off|r   |cffffff00/aa rarity|r list   |cffffff00/aa rarity blue off|r   |cffffff00/aa rarity 2 4|r   (names, colours or 0-5)")
    Print("|cffffff00/aa min <price>|r   |cffffff00/aa mindeposit <price>|r   |cffffff00/aa pages <n>|r   |cffffff00/aa auto on / off|r")
    Print("|cffffff00/aa skip [link]|r   |cffffff00/aa unskip [link]|r   |cffffff00/aa skiplist|r   |cffffff00/aa panel|r   |cffffff00/aa reset|r")
end

local function SkipCommand(rest, remove)
    local link = string.match(rest or "", "(|c.-|h.-|h|r)")
    local id   = ItemIdFromLink(link)
    local name = link and GetItemInfo(link)

    if not id then
        Print("Shift-click an item into the command, e.g. |cffffff00/aa " ..
              (remove and "unskip" or "skip") .. " [item]|r")
        return
    end

    if remove then
        db.skip[id] = nil
        Print("Will sell " .. (link or name or id) .. " again.")
    else
        db.skip[id] = name or tostring(id)
        Print("Never selling " .. (link or name or id) .. ".")
    end
end

local function HandleCommand(msg)
    msg = msg or ""

    local cmd, rest = string.match(msg, "^(%S*)%s*(.*)$")
    cmd = string.lower(cmd or "")

    if cmd == "" then
        ShowSettings()

    elseif cmd == "help" then
        ShowHelp()

    elseif cmd == "sell" or cmd == "start" then
        StartRun(rest ~= "" and rest or nil)

    elseif cmd == "stop" then
        if running then StopRun("Stopped") else Print("Not running.") end

    elseif cmd == "buyout" then
        local n = tonumber(rest)
        if n and n > 0 then
            db.buyoutMult = n
            UpdateRule()
            Print("Buyout is now |cffffff00" .. n .. "x|r the deposit.")
        else
            Print("Usage: /aa buyout <number>")
        end

    elseif cmd == "bid" then
        local n = tonumber(rest)
        if n and n > 0 then
            db.bidMult = n
            UpdateRule()
            Print("Opening bid is now |cffffff00" .. n .. "x|r the deposit.")
        else
            Print("Usage: /aa bid <number>")
        end

    elseif cmd == "undercut" then
        local arg = string.lower(rest)

        if arg == "on" or arg == "off" then
            db.undercut = (arg == "on")
            priceCache = {}
            UpdateRule()
            Print("Undercutting " .. (db.undercut and "|cff00ff00on|r - it overrides the deposit multiple whenever the item is already listed."
                                                  or "|cffff0000off|r - back to the deposit multiple."))
        elseif string.match(arg, "^%d+%.?%d*%%$") then
            -- Capped the same as the box, so the two ways in cannot disagree.
            db.undercutPct = math.min(100, tonumber(string.match(arg, "^(%d+%.?%d*)%%$")))
            priceCache = {}
            UpdateRule()
            Print("Undercutting by |cffffff00" .. db.undercutPct .. "%|r per item.")
        elseif ParseMoney(arg) then
            db.undercutFlat = ParseMoney(arg)
            priceCache = {}
            UpdateRule()
            Print("Undercutting by a flat |cffffff00" .. FormatMoney(db.undercutFlat) .. "|r per item.")
        else
            Print("Usage: /aa undercut on / off, /aa undercut 5%, /aa undercut 50s")
        end

    elseif cmd == "undercutbid" then
        local n = tonumber(rest)
        if n and n > 0 and n <= 100 then
            db.undercutBid = n
            Print("An undercut lot opens at |cffffff00" .. n .. "%|r of its buyout.")
        else
            Print("Usage: /aa undercutbid <1-100>")
        end

    elseif cmd == "floor" then
        local n = tonumber(rest)
        if n and n >= 0 then
            db.undercutFloor = n
            UpdateRule()
            Print("Undercutting stops at |cffffff00" .. n .. "x|r the deposit.")
        else
            Print("Usage: /aa floor <number> (0 removes the floor)")
        end

    elseif cmd == "duration" then
        local hours = tonumber(rest)
        local index = hours and DURATION_INDEX[hours]
        if index then
            db.duration = index
            Print("Listings run for |cffffff00" .. hours .. "h|r.")
        else
            Print("Usage: /aa duration 12 / 24 / 48")
        end

    elseif cmd == "normalize" then
        db.normalize = (string.lower(rest) == "on")
        Print("Duration normalising " .. (db.normalize and "|cff00ff00on|r - every duration prices off the 12h deposit."
                                                       or "|cffff0000off|r - a longer listing costs more."))

    elseif cmd == "gear" then
        db.gearOnly = (string.lower(rest) ~= "off")
        UpdateRule()
        Print(db.gearOnly and "Only things you can wear or wield - no recipes, reagents or trade goods."
                           or "Anything of a ticked rarity, gear or not.")

    elseif cmd == "quality" or cmd == "rarity" then
        local first, second = string.match(string.lower(rest), "^(%S*)%s*(%S*)$")
        local index = QUALITY_WORDS[first or ""]
        local other = QUALITY_WORDS[second or ""]

        if not index then
            Print("Rarities - selling " .. ScopeText())
            for quality = 0, MAX_QUALITY do
                Print("   " .. QualityName(quality) .. " " ..
                      (db.qualities[quality] and "|cff00ff00on|r" or "|cffff0000off|r"))
            end
            Print("|cffffff00/aa rarity blue off|r, |cffffff00/aa rarity purple|r to toggle, |cffffff00/aa rarity 2 4|r for a range")

        elseif other then
            -- Two named: that range on and everything else off, which is the
            -- old min/max command still working the way it used to.
            local low, high = math.min(index, other), math.max(index, other)
            for quality = 0, MAX_QUALITY do
                db.qualities[quality] = (quality >= low and quality <= high)
            end
            UpdateRule()
            Print("Selling " .. ScopeText() .. ".")

        else
            local on
            if second == "on" or second == "yes" then
                on = true
            elseif second == "off" or second == "no" then
                on = false
            else
                on = not db.qualities[index]        -- a bare name toggles
            end

            db.qualities[index] = on
            UpdateRule()
            Print(QualityName(index) .. (on and " will be sold." or " will be left alone.") ..
                  " |cff888888Selling " .. ScopeText() .. ".|r")
        end

    elseif cmd == "min" then
        local n = ParseMoney(rest)
        if n then
            db.minBuyout = math.max(1, n)
            Print("Minimum buyout is |cffffff00" .. FormatMoney(db.minBuyout) .. "|r.")
        else
            Print("Usage: /aa min <price>, e.g. /aa min 1g")
        end

    elseif cmd == "mindeposit" then
        local n = ParseMoney(rest)
        if n then
            db.minDeposit = math.max(1, n)
            Print("Deposit floor is |cffffff00" .. FormatMoney(db.minDeposit) .. "|r.")
        else
            Print("Usage: /aa mindeposit <price>, e.g. /aa mindeposit 1s")
        end

    elseif cmd == "pages" then
        local n = tonumber(rest)
        if n and n >= 1 then
            db.maxPages = math.floor(n)
            Print("Reading up to |cffffff00" .. db.maxPages .. "|r search page(s) per item.")
        else
            Print("Usage: /aa pages <number>")
        end

    elseif cmd == "auto" then
        db.auto = (string.lower(rest) == "on")
        Print("Auto-start at the auction house " .. (db.auto and "|cff00ff00on|r" or "|cffff0000off|r") .. ".")

    elseif cmd == "panel" then
        db.panel = not db.panel
        if db.panel and AtAuctionHouse() then panel:Show() else panel:Hide() end
        Print("Panel " .. (db.panel and "shown" or "hidden") .. ".")

    elseif cmd == "skip" then
        SkipCommand(rest, false)

    elseif cmd == "unskip" then
        SkipCommand(rest, true)

    elseif cmd == "skiplist" then
        local any = false
        for id, name in pairs(db.skip) do
            Print("never selling: " .. name .. " |cff888888(" .. id .. ")|r")
            any = true
        end
        if not any then
            Print("Skip list is empty.")
        end

    elseif cmd == "reset" then
        local skip = db.skip
        for key, value in pairs(defaults) do
            if key ~= "skip" and key ~= "point" then
                if type(value) == "table" then
                    -- A copy, or ticking a rarity box after a reset would be
                    -- editing the defaults table itself.
                    local copy = {}
                    for subKey, subValue in pairs(value) do
                        copy[subKey] = subValue
                    end
                    db[key] = copy
                else
                    db[key] = value
                end
            end
        end
        db.skip = skip
        UpdateRule()
        Print("Settings back to defaults (skip list kept).")

    else
        ShowHelp()
    end
end

-- For the Auction House page under Interface
-- (CENTURION_Options.lua). Set does what the matching /aa command does.
CenturionAutoAuction_Options = {
    Get = function(key)
        return db and db[key]
    end,
    Set = function(key, value)
        if not db then
            return
        end
        db[key] = value
        priceCache = {}
        UpdateRule()
        if key == "panel" and panel then
            if value and AtAuctionHouse() then panel:Show() else panel:Hide() end
        end
    end,
    FormatMoney = FormatMoney,
    -- "1g 50s", "75s", "120": the parts add up; nil if it is not money.
    ParseMoney = function(text)
        text = string.lower(string.gsub(text or "", "^%s*(.-)%s*$", "%1"))
        if text == "" then
            return nil
        end
        local total = 0
        local rest = string.gsub(text, "(%d+%.?%d*)%s*([gsc]?)", function(amount, suffix)
            total = total + (ParseMoney(amount .. suffix) or 0)
            return ""
        end)
        if string.match(rest, "%S") then
            return nil
        end
        return total
    end,
}

SLASH_CENTURIONAUTOAUCTION1 = "/aa"
SLASH_CENTURIONAUTOAUCTION2 = "/autoauction"
SlashCmdList["CENTURIONAUTOAUCTION"] = HandleCommand

--=============================================================================
-- Events and the ticker
--=============================================================================

frame = CreateFrame("Frame", "CenturionAutoAuctionDriver")
frame:RegisterEvent("ADDON_LOADED")
frame:RegisterEvent("VARIABLES_LOADED") -- FrameXML gets no ADDON_LOADED of its own
frame:RegisterEvent("PLAYER_LOGIN")
frame:RegisterEvent("AUCTION_HOUSE_SHOW")
frame:RegisterEvent("AUCTION_HOUSE_CLOSED")
frame:RegisterEvent("AUCTION_ITEM_LIST_UPDATE")

frame:SetScript("OnEvent", function(self, event, arg1)
    if event == "ADDON_LOADED" or event == "VARIABLES_LOADED" then
        if (event == "ADDON_LOADED" and arg1 ~= ADDON_NAME) or db then
            return
        end

        CENTURION_AUTOAUCTION_DB = CENTURION_AUTOAUCTION_DB or {}
        db = CENTURION_AUTOAUCTION_DB

        -- Settings saved before rarities became individual switches carry a
        -- floor and a ceiling instead. Turn that range into the set it stood
        -- for, so an existing filter is kept rather than quietly reset.
        if db.qualities == nil and db.minQuality then
            db.qualities = {}
            for quality = 0, MAX_QUALITY do
                db.qualities[quality] = (quality >= db.minQuality
                    and quality <= (db.maxQuality or db.minQuality))
            end
        end

        db.minQuality = nil
        db.maxQuality = nil

        -- The undercut used to be a percentage and shipped at 5. Lowering the
        -- DEFAULT to zero does nothing for a character that has already saved
        -- the key, so every existing setup carried on quietly taking 5% off the
        -- top of the flat step and the panel dutifully said "1c + 5%".
        --
        -- Cleared once, behind a marker, so somebody who deliberately sets a
        -- percentage afterwards keeps it instead of losing it on every login.
        if not db.flatUndercutDone then
            db.undercutPct = 0
            db.flatUndercutDone = true
        end

        for key, value in pairs(defaults) do
            if db[key] == nil then
                if type(value) == "table" then
                    -- Copied, not shared. Handing over the defaults table itself
                    -- would let a saved setting edit the defaults, and an empty
                    -- table here would leave every rarity switched off.
                    local copy = {}
                    for subKey, subValue in pairs(value) do
                        copy[subKey] = subValue
                    end
                    db[key] = copy
                else
                    db[key] = value
                end
            end
        end

        playerName = UnitName("player")

        BuildPanel()
        UpdateRule()

    elseif event == "PLAYER_LOGIN" then
        -- Read again here because the owner name is what keeps the undercut off
        -- your own listings, and it is not worth trusting to load order.
        playerName = UnitName("player")

    elseif event == "AUCTION_HOUSE_SHOW" then
        atAH = true
        priceCache = {}
        if db.panel then
            UpdateStatus("")
            panel:Show()
        end
        if db.auto then
            StartRun(nil)
        end

    elseif event == "AUCTION_HOUSE_CLOSED" then
        atAH = false
        if running then
            StopRun("Auction house closed")
        end
        panel:Hide()

    elseif event == "AUCTION_ITEM_LIST_UPDATE" then
        OnAuctionListUpdate()
    end
end)

frame:SetScript("OnUpdate", function(self, elapsed)
    if not running then
        return
    end

    timer = timer + elapsed
    if timer < TICK then
        return
    end
    timer = 0

    Step()
end)
