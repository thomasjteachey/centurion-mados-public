-- Cast-time heals from Spell::StartHealPrediction. Key both ends by GUID:
-- several bars can show the same unit, and replacing a target or swapping a
-- vehicle seat does not necessarily change a bar's numeric value.
local casts = {}
local driver = CreateFrame("Frame")
local bars = {}
CenturionHealPrediction = bars

local function Totals(guid, healer)
	local total, blocked, latest = 0, 0, 0
	for source, cast in pairs(casts) do
		local heal = cast.targets[guid]
		if heal and (not healer or source == healer) then
			total = total + heal.amount
			if heal.time >= latest then
				latest, blocked = heal.time, heal.blocked
			end
		end
	end
	return total, blocked
end

function UnitGetIncomingHeals(unit, healer)
	local guid = UnitGUID(unit)
	local source = healer and UnitGUID(healer)
	if guid and (not healer or source) then
		local amount = Totals(guid, source)
		if amount > 0 then return amount end
	end
end

local function Segment(texture, bar, start, size)
	if size <= 0 then
		texture:Hide()
		return
	end
	texture:ClearAllPoints()
	texture:SetPoint("TOPLEFT", bar, "TOPLEFT", start, 0)
	texture:SetPoint("BOTTOMLEFT", bar, "BOTTOMLEFT", start, 0)
	texture:SetWidth(size)
	texture:Show()
end

local function Draw(bar)
	local view = bars[bar]
	if not view.healEnd and not next(casts) then return end
	local unit = bar.unit or view.unit
	local guid = next(casts) and unit and UnitGUID(unit)
	local total, blocked = 0, 0
	if guid and bar:IsVisible() and not UnitIsDeadOrGhost(unit) then
		total, blocked = Totals(guid)
	end
	local low, high = bar:GetMinMaxValues()
	local width = bar:GetWidth()
	if total == 0 or high <= low or width <= 0 then
		if not view.healEnd then return end
		view.mine:Hide()
		view.others:Hide()
		view.blocked:Hide()
		view.glow:Hide()
		view.healEnd = nil
	else
		local scale = width / (high - low)
		local health = math.max(0, bar:GetValue() - low)
		local start = math.max(0, health - blocked)
		local limit = (high - low) * (view.compact and 1.05 or 1)
		local shown = math.min(total, math.max(0, limit - start))
		local mine = math.min(shown, UnitGetIncomingHeals(unit, "player") or 0)
		Segment(view.mine, bar, start * scale, mine * scale)
		-- Compact frames chain directly from the health texture when
		-- there is no personal segment to carry the absorb offset.
		local otherStart = view.compact and mine == 0 and health or start + mine
		Segment(view.others, bar, otherStart * scale, (shown - mine) * scale)
		Segment(view.blocked, bar, (start + shown) * scale, (health - start - shown) * scale)
		if blocked > health then
			view.glow:SetHeight(bar:GetHeight() * 2.2)
			view.glow:Show()
		else
			view.glow:Hide()
		end
		view.healEnd = math.max(health, start + shown) * scale
	end
	if view.updateShield then view.updateShield() end
end

local function Attach(unit, bar)
	if not bar or not unit then return end
	if not bars[bar] then
		local compact = unit:match("^raid") ~= nil
		local function Fill(r, g, b)
			local texture = bar:CreateTexture(nil, "OVERLAY")
			texture:SetTexture(r / 255, g / 255, b / 255, 1)
			texture:Hide()
			return texture
		end
		local glow = bar:CreateTexture(nil, "OVERLAY")
		glow:SetTexture("Interface\\CastingBar\\UI-CastingBar-Spark")
		glow:SetBlendMode("ADD")
		glow:SetPoint("CENTER", bar, "LEFT")
		glow:SetWidth(16)
		glow:Hide()
		bars[bar] = {
			compact = compact,
			mine = compact and Fill(11, 136, 105) or Fill(0, 211, 195),
			others = compact and Fill(21, 89, 72) or Fill(0, 161, 142),
			blocked = Fill(108, 166, 13),
			glow = glow,
		}
		bar:HookScript("OnValueChanged", Draw)
		bar:HookScript("OnSizeChanged", Draw)
		bar:HookScript("OnShow", Draw)
		if bar:HasScript("OnMinMaxChanged") then bar:HookScript("OnMinMaxChanged", Draw) end
	end
	bars[bar].unit = unit
	Draw(bar)
end

-- Stock bars already exist when embedded modules load. Raid pullouts and
-- other late-created unit frames go through the shared health initializer.
Attach("player", PlayerFrameHealthBar)
Attach("pet", PetFrameHealthBar)
Attach("target", TargetFrameHealthBar)
Attach("focus", FocusFrameHealthBar)
Attach("targettarget", TargetFrameToTHealthBar)
Attach("focustarget", FocusFrameToTHealthBar)
for i = 1, 4 do
	local prefix = "PartyMemberFrame" .. i
	Attach("party" .. i, _G[prefix .. "HealthBar"])
	Attach("partypet" .. i, _G[prefix .. "PetFrameHealthBar"])
end
hooksecurefunc("UnitFrameHealthBar_Initialize", Attach)

local function Refresh()
	for bar in pairs(bars) do Draw(bar) end
end

-- Normally the server clears the cast at completion or interruption. Time
-- it out too, in case the observer moves out of range before the last line.
local function Expire(self)
	local now, changed = GetTime(), false
	for source, cast in pairs(casts) do
		if now >= cast.expires then
			casts[source], changed = nil, true
		end
	end
	if changed then Refresh() end
	if not next(casts) then self:SetScript("OnUpdate", nil) end
end

local function Receive(message)
	local source, id, ms, rest = message:match("^HP:(%x+):(%d+):(%d+)(.*)$")
	if not source or #source ~= 16 then return end
	source, ms = "0x" .. source, tonumber(ms)
	local cast = casts[source]
	if rest == "" then
		if not cast or cast.id ~= id then return end
		if ms == 0 then
			casts[source] = nil
			Refresh()
		else
			cast.expires = GetTime() + ms / 1000
		end
		return
	end
	local guid, amount, blocked = rest:match("^:(%x+):(%d+):(%d+)$")
	if not guid or #guid ~= 16 or ms == 0 then return end
	if not cast or cast.id ~= id then
		cast = { id = id, targets = {} }
		casts[source] = cast
	end
	local now = GetTime()
	cast.expires = now + ms / 1000
	cast.targets["0x" .. guid] = { amount = tonumber(amount), blocked = tonumber(blocked), time = now }
	driver:SetScript("OnUpdate", Expire)
	Refresh()
end

for _, event in ipairs({
	"CHAT_MSG_ADDON", "PLAYER_ENTERING_WORLD", "PLAYER_TARGET_CHANGED", "PLAYER_FOCUS_CHANGED",
	"UNIT_TARGET", "UNIT_PET", "UNIT_ENTERED_VEHICLE", "UNIT_EXITED_VEHICLE",
	"PARTY_MEMBERS_CHANGED", "RAID_ROSTER_UPDATE", "PLAYER_DEAD",
}) do
	driver:RegisterEvent(event)
end
driver:SetScript("OnEvent", function(self, event, prefix, message, channel, sender)
	if event == "CHAT_MSG_ADDON" then
		if prefix == "CCGAME" and channel == "WHISPER" and sender == "" and type(message) == "string" then
			Receive(message)
		end
	elseif event == "PLAYER_ENTERING_WORLD" then
		casts = {}
		Refresh()
	elseif next(casts) then
		Refresh()
	end
end)
