-- CENTURION_Balin: the client side of Balin's Tomb's WC3 hero layer
-- (server: Battlegrounds/Zones/BattlegroundBLTHero.h, which documents the protocol).
--   in  (CHAT_MSG_ADDON, prefix CCGAME):  BLTHERO:STATE:... NONE INFO:<code> PICKER:<codes> LEARN LEVELUP:<n> DEATH
--                                         INV:<gold>:<6 slots> SHOP:<shop code> ERR:<text>
--                                         FOG:... (the fog of war, for the client's CenturionWarFog)
--                                         BOARD:<cp>:<of>:<side>:<of>:<death %>:<boss %>:<boss> BROW:<i>:<n>:<name>:<tries>:<row>
--   out (SendAddonMessage CCGAMEREQ):     BLT:LEARN:<slot> BLT:PICK:<code|RANDOM> BLT:SAME BLT:NEW BLT:REPICK BLT:STATE
--                                         BLT:USE:<slot> BLT:SELL:<slot> BLT:DROP:<slot> BLT:SWAP:<a>:<b> BLT:BUY:<code> BLT:INV BLT:FOG
-- Hero data (names, icons, tooltips, per-level numbers) is HeroData.lua, items and shops ItemData.lua,
-- both generated with the server's.

local D = CENTURION_BalinData
local PREFIX = "BLTHERO:"
local SLOT_KEYS = { " (Z)", " (X)", " (C)", " (V)", "" }   -- bar slots 1-4; Attribute Bonus has no button

local state = nil          -- the parsed STATE line, nil without a hero
local pending = {}         -- frames built lazily

local function Send(request)
	local me = UnitName("player")
	if ( me ) then
		SendAddonMessage("CCGAMEREQ", "BLT:" .. request, "WHISPER", me)
	end
end

local function Split(text, sep)
	-- (Lua 5.1's gmatch with "[^sep]*" yields stray empty fields, so find by hand.)
	local out, start = {}, 1
	while true do
		local at = string.find(text, sep, start, true)
		if ( not at ) then
			table.insert(out, string.sub(text, start))
			return out
		end
		table.insert(out, string.sub(text, start, at - 1))
		start = at + 1
	end
end

local function Colorize(text)
	return (string.gsub(text or "", "\\n", "\n"))
end

-- WC3's rule: level N of an ability needs hero level max(1, req + (N - 1) * skip).
local function RequiredLevel(ability, nextLevel)
	local skip = (ability.levelSkip and ability.levelSkip > 0) and ability.levelSkip or 3
	return math.max(1, (ability.reqLevel or 0) + (nextLevel - 1) * skip)
end

local function Backdrop(frame)
	frame:SetBackdrop({ bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
		edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border", tile = true, tileSize = 32, edgeSize = 24,
		insets = { left = 6, right = 6, top = 6, bottom = 6 } })
end

local function IconButton(parent, size)
	local b = CreateFrame("Button", nil, parent)
	b:SetWidth(size)
	b:SetHeight(size)
	b.icon = b:CreateTexture(nil, "ARTWORK")
	b.icon:SetAllPoints()
	b:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
	b.text = b:CreateFontString(nil, "OVERLAY", "NumberFontNormal")
	b.text:SetPoint("BOTTOMRIGHT", -2, 2)
	return b
end

local function Tooltip(owner, title, body)
	GameTooltip:SetOwner(owner, "ANCHOR_RIGHT")
	GameTooltip:SetText(title, 1, 0.82, 0)
	if ( body and body ~= "" ) then
		GameTooltip:AddLine(Colorize(body), 1, 1, 1, true)
	end
	GameTooltip:Show()
end

-- --------------------------------------------------------------- the console

local console = CreateFrame("Frame", "CENTURION_BalinConsole", UIParent)
console:SetWidth(360)
console:SetHeight(96)
console:SetPoint("BOTTOM", UIParent, "BOTTOM", 0, 120)
Backdrop(console)
console:Hide()
console:SetMovable(true)
console:EnableMouse(true)
console:RegisterForDrag("LeftButton")
console:SetScript("OnDragStart", console.StartMoving)
console:SetScript("OnDragStop", console.StopMovingOrSizing)

console.portrait = IconButton(console, 56)
console.portrait:SetPoint("TOPLEFT", 12, -12)

console.name = console:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
console.name:SetPoint("TOPLEFT", console.portrait, "TOPRIGHT", 10, 0)
console.level = console:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
console.level:SetPoint("TOPLEFT", console.name, "BOTTOMLEFT", 0, -2)

console.xp = CreateFrame("StatusBar", nil, console)
console.xp:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
console.xp:SetStatusBarColor(0.58, 0.0, 0.55)
console.xp:SetWidth(170)
console.xp:SetHeight(10)
console.xp:SetPoint("TOPLEFT", console.level, "BOTTOMLEFT", 0, -4)
-- A dark track and the numbers on it, so the bar shows at 0 XP too (WC3's console bar).
console.xp.bg = console.xp:CreateTexture(nil, "BACKGROUND")
console.xp.bg:SetTexture(0, 0, 0, 0.6)
console.xp.bg:SetPoint("TOPLEFT", -1, 1)
console.xp.bg:SetPoint("BOTTOMRIGHT", 1, -1)
console.xp.text = console.xp:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
console.xp.text:SetPoint("CENTER", 0, 0)
console.xp:EnableMouse(true)
console.xp:SetScript("OnEnter", function(self)
	if ( state ) then
		Tooltip(self, "Experience", string.format("%d / %d", state.xp, state.xpNext))
	end
end)
console.xp:SetScript("OnLeave", GameTooltip_Hide)

console.stats = console:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
console.stats:SetPoint("TOPLEFT", console.xp, "BOTTOMLEFT", 0, -4)
console.stats:SetJustifyH("LEFT")

console.learn = IconButton(console, 36)
console.learn:SetPoint("TOPRIGHT", -12, -12)
console.learn.icon:SetTexture(D.ICONS.skillz)
console.learn:SetScript("OnClick", function() CENTURION_Balin_ToggleLearn() end)
console.learn:SetScript("OnEnter", function(self) Tooltip(self, "Hero Abilities", "Learn new hero abilities.") end)
console.learn:SetScript("OnLeave", GameTooltip_Hide)
console.learn.glow = console.learn:CreateTexture(nil, "OVERLAY")
console.learn.glow:SetTexture("Interface\\Buttons\\CheckButtonGlow")
console.learn.glow:SetBlendMode("ADD")
console.learn.glow:SetPoint("CENTER")
console.learn.glow:SetWidth(64)
console.learn.glow:SetHeight(64)

console.repick = CreateFrame("Button", nil, console, "UIPanelButtonTemplate")
console.repick:SetWidth(70)
console.repick:SetHeight(20)
console.repick:SetPoint("BOTTOMRIGHT", -12, 12)
console.repick:SetText("Repick")
console.repick:SetScript("OnClick", function() Send("REPICK") end)

-- WoW's own XP bar. The character came in at its real level (often the cap), so FrameXML hid the bar and
-- showed the max-level art; the server sets the hero's level in place, which fires no PLAYER_LEVEL_UP, so
-- nothing would bring the bar back. With a hero up it shows the hero's WC3 XP (the server fills PLAYER_XP and
-- PLAYER_NEXT_LEVEL_XP); without one FrameXML decides again from the real level.
local function WowXpBar(level)
	if ( ReputationWatchBar_Update ) then
		ReputationWatchBar_Update(level or UnitLevel("player"))
	end
	if ( level ) then
		if ( MainMenuExpBar ) then MainMenuExpBar:Show() end
		if ( MainMenuBarMaxLevelBar ) then MainMenuBarMaxLevelBar:Hide() end
		if ( MainMenuExpBar_Update ) then MainMenuExpBar_Update() end
	end
end

local function DrawConsole()
	if ( not state ) then
		console:Hide()
		return
	end
	local hero = D.HEROES[state.code]
	if ( not hero ) then
		console:Hide()
		return
	end
	console.portrait.icon:SetTexture(hero.icon)
	console.name:SetText(hero.name)
	console.level:SetText(string.format("Level %d %s", state.level, hero.title))
	local span = math.max(1, state.xpNext - state.xpLevel)
	console.xp:SetMinMaxValues(0, span)
	console.xp:SetValue(math.max(0, state.xp - state.xpLevel))
	console.xp.text:SetText(string.format("%d / %d", math.max(0, state.xp - state.xpLevel), span))
	local bonus = state.bonus > 0 and string.format(" |cff00ff00+%d|r", state.bonus) or ""
	console.stats:SetText(string.format("Damage %d - %d   Armor %.1f\nStr %d%s   Agi %d%s   Int %d%s",
		state.dmgMin, state.dmgMax, state.armor, state.str - state.bonus, bonus, state.agi - state.bonus, bonus,
		state.int - state.bonus, bonus))
	console.learn.text:SetText(state.points > 0 and state.points or "")
	if ( state.points > 0 ) then console.learn.glow:Show() else console.learn.glow:Hide() end
	if ( state.canRepick ) then console.repick:Show() else console.repick:Hide() end
	console:Show()
end

-- --------------------------------------------------------------- the learn card

local learn = CreateFrame("Frame", "CENTURION_BalinLearn", UIParent)
learn:SetWidth(5 * 44 + 24)
learn:SetHeight(72)
learn:SetPoint("BOTTOM", console, "TOP", 0, 4)
Backdrop(learn)
learn:Hide()
learn.buttons = {}
for slot = 1, 5 do
	local b = IconButton(learn, 40)
	b:SetPoint("LEFT", 12 + (slot - 1) * 44, 0)
	b.slot = slot
	b:SetScript("OnClick", function(self) Send("LEARN:" .. (self.slot - 1)) end)
	b:SetScript("OnEnter", function(self)
		if ( not self.ability ) then return end
		local a = self.ability
		local nextLevel = self.learned + 1
		local title = string.format("Learn %s - [|cffffcc00Level %d|r]%s", a.name, math.min(nextLevel, a.levels), SLOT_KEYS[self.slot])
		local body = a.researchUbertip or ""
		if ( nextLevel > a.levels ) then
			body = "Fully learned."
		elseif ( state and state.level < RequiredLevel(a, nextLevel) ) then
			body = body .. string.format("\n\n|cffff2020Requires hero level %d.|r", RequiredLevel(a, nextLevel))
		end
		Tooltip(self, title, body)
	end)
	b:SetScript("OnLeave", GameTooltip_Hide)
	learn.buttons[slot] = b
end
local cancel = IconButton(learn, 20)
cancel:SetPoint("TOPRIGHT", -4, -4)
cancel.icon:SetTexture(D.ICONS.cancel)
cancel:SetScript("OnClick", function() learn:Hide() end)
learn:EnableKeyboard(false)
table.insert(UISpecialFrames, "CENTURION_BalinLearn")

local function DrawLearn()
	if ( not state ) then
		learn:Hide()
		return
	end
	local hero = D.HEROES[state.code]
	for slot = 1, 5 do
		local b = learn.buttons[slot]
		local code = hero and hero.abilities[slot]
		local a = code and D.ABILITIES[code]
		b.ability = a
		b.learned = state.learned[slot] or 0
		if ( a ) then
			b.icon:SetTexture(a.researchIcon ~= "" and a.researchIcon or a.icon)
			b.text:SetText(b.learned > 0 and b.learned or "")
			local nextLevel = b.learned + 1
			local can = state.points > 0 and nextLevel <= a.levels and state.level >= RequiredLevel(a, nextLevel)
			b.icon:SetDesaturated(not can)
			b:Show()
		else
			b:Hide()
		end
	end
end

function CENTURION_Balin_ToggleLearn()
	if ( learn:IsShown() ) then
		learn:Hide()
	elseif ( state ) then
		DrawLearn()
		learn:Show()
	end
end

-- --------------------------------------------------------------- the picker and the info board

local picker = CreateFrame("Frame", "CENTURION_BalinPicker", UIParent)
picker:SetWidth(12 * 44 + 24)
picker:SetHeight(110)
picker:SetPoint("CENTER", 0, 120)
Backdrop(picker)
picker:Hide()
picker.title = picker:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
picker.title:SetPoint("TOP", 0, -14)
picker.title:SetText("Choose your hero")
picker.buttons = {}
for i = 1, 12 do
	local b = IconButton(picker, 40)
	b:SetPoint("BOTTOMLEFT", 12 + (i - 1) * 44, 16)
	b:SetScript("OnClick", function(self) Send("PICK:" .. self.code) end)
	b:SetScript("OnEnter", function(self)
		local hero = D.HEROES[self.code]
		if ( hero ) then
			Tooltip(self, hero.name .. " - " .. hero.title, hero.ubertip)
		else
			Tooltip(self, "Random Hero", "Picks one of the free heroes at random.")
		end
	end)
	b:SetScript("OnLeave", GameTooltip_Hide)
	picker.buttons[i] = b
end
table.insert(UISpecialFrames, "CENTURION_BalinPicker")

local function ShowPicker(codes)
	local list = {}
	for _, code in ipairs(Split(codes, ",")) do
		if ( code ~= "" and D.HEROES[code] ) then
			table.insert(list, code)
		end
	end
	table.insert(list, "RANDOM")
	for i = 1, 12 do
		local b = picker.buttons[i]
		local code = list[i]
		if ( code ) then
			b.code = code
			b.icon:SetTexture(code == "RANDOM" and D.ICONS.random or D.HEROES[code].icon)
			b:Show()
		else
			b:Hide()
		end
	end
	picker:Show()
end

local board = CreateFrame("Frame", "CENTURION_BalinInfo", UIParent)
board:SetWidth(380)
board:SetHeight(220)
board:SetPoint("RIGHT", UIParent, "RIGHT", -60, 60)
Backdrop(board)
board:Hide()
board.name = board:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
board.name:SetPoint("TOPLEFT", 16, -16)
board.text = board:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
board.text:SetPoint("TOPLEFT", board.name, "BOTTOMLEFT", 0, -8)
board.text:SetWidth(348)
board.text:SetJustifyH("LEFT")
board.icons = {}
for i = 1, 5 do
	local b = IconButton(board, 32)
	b:SetPoint("BOTTOMLEFT", 16 + (i - 1) * 36, 14)
	b:SetScript("OnEnter", function(self)
		if ( self.ability ) then Tooltip(self, self.ability.name, self.ability.researchUbertip) end
	end)
	b:SetScript("OnLeave", GameTooltip_Hide)
	board.icons[i] = b
end
board.hint = board:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
board.hint:SetPoint("BOTTOMRIGHT", -16, 18)
board.hint:SetText("Click again to choose")
table.insert(UISpecialFrames, "CENTURION_BalinInfo")

local function ShowInfo(code)
	local hero = D.HEROES[code]
	if ( not hero ) then
		board.name:SetText("Random Hero")
		board.text:SetText("One of the free heroes, chosen at random.")
		for i = 1, 5 do board.icons[i]:Hide() end
	else
		board.name:SetText(hero.name .. " - " .. hero.title)
		board.text:SetText(Colorize(hero.ubertip) .. string.format("\n\nStr %d  Agi %d  Int %d  (primary: %s)",
			hero.str, hero.agi, hero.int, hero.primary))
		for i = 1, 5 do
			local a = D.ABILITIES[hero.abilities[i] or ""]
			local b = board.icons[i]
			b.ability = a
			if ( a ) then
				b.icon:SetTexture(a.researchIcon ~= "" and a.researchIcon or a.icon)
				b:Show()
			else
				b:Hide()
			end
		end
	end
	board:Show()
end

-- --------------------------------------------------------------- the death dialog

StaticPopupDialogs["CENTURION_BALIN_DEATH"] = {
	text = "Your hero has fallen.",
	button1 = "Same hero again",
	button2 = "Choose new hero",
	OnAccept = function() Send("SAME") end,
	OnCancel = function(_, _, reason)
		if ( reason == "clicked" ) then Send("NEW") end
	end,
	timeout = 0,
	whileDead = 1,
	hideOnEscape = 0,
}

-- --------------------------------------------------------------- live 3D portraits (WC3)
-- The 3.3.5 portrait addons' technique (Adapt, Round3DPortraits): a PlayerModel laid over a unit
-- frame's portrait, SetUnit only when the unit's GUID changes, SetCamera(0) once the model has
-- loaded. The client-tweaks DLL (portrait.cpp) hands SetUnit the unit's WC3 portrait model
-- (<model>_portrait.m2) with its own camera, so these are the WC3 portraits, animated, and they
-- play Talk when their unit speaks. Models cannot be masked round: on the round frames the model
-- fills the square inside the circle and the stock portrait behind it is darkened. Only in
-- Balin's Tomb; anywhere else the frames keep their stock portraits.

local PORTRAIT_TEXTURES = {
	player = "PlayerPortrait", target = "TargetFramePortrait", focus = "FocusFramePortrait",
	targettarget = "TargetFrameToTPortrait", pet = "PetPortrait",
	party1 = "PartyMemberFrame1Portrait", party2 = "PartyMemberFrame2Portrait",
	party3 = "PartyMemberFrame3Portrait", party4 = "PartyMemberFrame4Portrait",
}
local INSIDE_CIRCLE = 0.68      -- the model's side, as a share of the portrait's width
local CAMERA_RETRY = 1.0        -- seconds of SetCamera(0) after a SetUnit (the model loads late)
local TALK_TIME = 2.5
local ANIM_STAND, ANIM_TALK = 0, 60

local live = {}                 -- every live model: round frames and the console
local round = {}                -- unit -> its round-frame model (false: no such frame)
local inBalin = false

local function NewModel(parent)
	local model = CreateFrame("PlayerModel", nil, parent)
	model.camera = 0
	model.talk = false
	model:SetScript("OnUpdate", function(self, elapsed)
		if ( self.camera > 0 ) then
			self.camera = self.camera - elapsed
			self:SetCamera(0)
		end
		if ( self.talk ) then
			self.talk = self.talk - elapsed
			if ( self.talk <= 0 ) then
				self.talk = false
				self:SetSequence(ANIM_STAND)
			end
		end
	end)
	table.insert(live, model)
	return model
end

local function ShowUnit(model, unit)
	local guid = UnitGUID(unit)
	if ( not guid or not UnitIsVisible(unit) ) then
		model.guid = nil
		model:Hide()
		return false
	end
	model:Show()
	if ( model.guid ~= guid ) then
		model.guid = guid
		model.talk = false
		model:ClearModel()
		model:SetUnit(unit)
		model.camera = CAMERA_RETRY
		model:SetCamera(0)
	end
	return true
end

local function RoundPortrait(unit)
	local slot = round[unit]
	if ( slot == nil ) then
		local texture = _G[PORTRAIT_TEXTURES[unit]]
		if ( not texture ) then
			round[unit] = false     -- a unit frame addon replaced that frame
			return nil
		end
		local parent = texture:GetParent()
		local model = NewModel(parent)
		model:SetFrameLevel(parent:GetFrameLevel())   -- under the frame's child icons
		model:SetPoint("CENTER", texture, "CENTER")
		model.texture = texture
		model.unit = unit
		model:Hide()
		round[unit] = model
		slot = model
	end
	return slot or nil
end

local function RefreshRound(unit)
	local model = RoundPortrait(unit)
	if ( not model ) then
		return
	end
	local size = model.texture:GetWidth() * INSIDE_CIRCLE
	model:SetWidth(size)
	model:SetHeight(size)
	if ( inBalin and ShowUnit(model, unit) ) then
		model.texture:SetVertexColor(0.08, 0.08, 0.08)
	else
		model.guid = nil
		model:Hide()
		model.texture:SetVertexColor(1, 1, 1)
	end
end

local function RefreshAllRound()
	for unit in pairs(PORTRAIT_TEXTURES) do
		RefreshRound(unit)
	end
end

-- The console's portrait slot is square, like WC3's: the whole slot is the model.
console.model = NewModel(console.portrait)
console.model:SetAllPoints(console.portrait)
console.model:SetFrameLevel(console.portrait:GetFrameLevel() + 1)
console.model.unit = "player"
console:HookScript("OnShow", function()
	console.model.guid = nil
	console.portrait.icon:SetAlpha(ShowUnit(console.model, "player") and 0 or 1)
end)

-- Somebody yells (Aragorn, Legolas, Glarug... or the player playing the hero): that unit's portraits talk.
local function Speak(text)
	local speaker = string.match(text or "", "^([^:]+):")
	if ( not speaker ) then
		return
	end
	local hero = state and D.HEROES[state.code]
	for _, model in ipairs(live) do
		local unit = model.unit
		if ( model:IsShown() and unit and (UnitName(unit) == speaker
				or (UnitIsUnit(unit, "player") and hero and hero.name == speaker)) ) then
			model:SetSequence(ANIM_TALK)
			model.talk = TALK_TIME
		end
	end
end

local UNIT_EVENT_UNITS = { UNIT_MODEL_CHANGED = true, UNIT_PORTRAIT_UPDATE = true }
local portraitEvents = CreateFrame("Frame")
for _, event in ipairs({ "PLAYER_ENTERING_WORLD", "ZONE_CHANGED_NEW_AREA", "PLAYER_TARGET_CHANGED",
		"PLAYER_FOCUS_CHANGED", "PARTY_MEMBERS_CHANGED", "UNIT_PET", "UNIT_TARGET", "UNIT_MODEL_CHANGED",
		"UNIT_PORTRAIT_UPDATE", "CHAT_MSG_RAID_BOSS_EMOTE", "CHAT_MSG_MONSTER_YELL", "CHAT_MSG_MONSTER_SAY",
		"CHAT_MSG_YELL" }) do
	portraitEvents:RegisterEvent(event)
end
portraitEvents:SetScript("OnEvent", function(self, event, arg1, arg2)
	if ( event == "CHAT_MSG_RAID_BOSS_EMOTE" ) then
		Speak(arg1)
		return
	elseif ( event == "CHAT_MSG_MONSTER_YELL" or event == "CHAT_MSG_MONSTER_SAY" or event == "CHAT_MSG_YELL" ) then
		Speak((arg2 or "") .. ": " .. (arg1 or ""))   -- (message, speaker)
		return
	end
	if ( event == "PLAYER_ENTERING_WORLD" or event == "ZONE_CHANGED_NEW_AREA" ) then
		inBalin = GetRealZoneText() == "Balin's Tomb"
	end
	if ( UNIT_EVENT_UNITS[event] and arg1 ) then
		-- the unit's model changed: rebuild every portrait showing it
		for _, model in ipairs(live) do
			if ( model.unit and UnitIsUnit(model.unit, arg1) ) then
				model.guid = nil
			end
		end
	end
	RefreshAllRound()
	if ( console:IsShown() ) then
		console.model.guid = nil
		ShowUnit(console.model, "player")
	end
end)
-- Units walk in and out of view without an event: re-check twice a second.
local recheck = 0
portraitEvents:SetScript("OnUpdate", function(self, elapsed)
	recheck = recheck + elapsed
	if ( recheck >= 0.5 ) then
		recheck = 0
		if ( inBalin ) then
			for unit in pairs(PORTRAIT_TEXTURES) do
				local model = round[unit]
				if ( model and (model:IsShown() ~= (UnitExists(unit) and UnitIsVisible(unit) and true or false)) ) then
					RefreshRound(unit)
				end
			end
		end
	end
end)

-- --------------------------------------------------------------- the inventory and gold

-- The hero's six WC3 item slots (2 wide, 3 high as in WC3's console) and the party's gold
-- currency. Left-click uses, right-click at an open shop sells, shift-right-click drops,
-- dragging one slot onto another swaps them. The server keeps the items (BattlegroundBLTItems.cpp).
local I = CENTURION_BalinItems
local inv = { gold = 0, slots = {} }      -- slots[i] = { code, charges, cd } or nil
local shop = nil                          -- the open shop's type code

local inventory = CreateFrame("Frame", "CENTURION_BalinInventory", UIParent)
inventory:SetWidth(2 * 40 + 20)
inventory:SetHeight(3 * 40 + 42)
inventory:SetPoint("BOTTOMLEFT", console, "BOTTOMRIGHT", 4, 0)
Backdrop(inventory)
inventory:Hide()

inventory.gold = inventory:CreateFontString(nil, "OVERLAY", "GameFontNormal")
inventory.gold:SetPoint("TOP", 0, -12)

local function ItemIcon(code)
	local item = I and I.ITEMS[code]
	return item and item.icon or "Interface\\Icons\\INV_Misc_QuestionMark"
end

local function ItemTooltip(owner, code, extra)
	local item = I and I.ITEMS[code]
	if ( not item ) then
		return
	end
	GameTooltip:SetOwner(owner, "ANCHOR_RIGHT")
	GameTooltip:SetText(item.name, 1, 0.82, 0)
	if ( item.tip and item.tip ~= "" ) then
		GameTooltip:AddLine(Colorize(item.tip), 1, 1, 1, true)
	end
	for _, line in ipairs(extra or {}) do
		GameTooltip:AddLine(line, 0.6, 0.8, 1, true)
	end
	GameTooltip:Show()
end

local dragFrom = nil
inventory.buttons = {}
for i = 1, 6 do
	local b = IconButton(inventory, 36)
	local col, row = (i - 1) % 2, math.floor((i - 1) / 2)
	b:SetPoint("TOPLEFT", 12 + col * 40, -32 - row * 40)
	b.invSlot = i
	b.border = b:CreateTexture(nil, "BACKGROUND")
	b.border:SetTexture(0, 0, 0, 0.5)
	b.border:SetPoint("TOPLEFT", -1, 1)
	b.border:SetPoint("BOTTOMRIGHT", 1, -1)
	b.cooldown = CreateFrame("Cooldown", nil, b, "CooldownFrameTemplate")
	b.cooldown:SetAllPoints()
	b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
	b:RegisterForDrag("LeftButton")
	b:SetScript("OnClick", function(self, button)
		local slot = inv.slots[self.invSlot]
		if ( not slot ) then
			return
		end
		if ( button == "RightButton" ) then
			if ( IsShiftKeyDown() ) then
				Send("DROP:" .. (self.invSlot - 1))
			elseif ( shop ) then
				Send("SELL:" .. (self.invSlot - 1))
			end
		else
			Send("USE:" .. (self.invSlot - 1))
		end
	end)
	b:SetScript("OnDragStart", function(self)
		if ( inv.slots[self.invSlot] ) then
			dragFrom = self.invSlot
		end
	end)
	b:SetScript("OnDragStop", function(self)
		local target = GetMouseFocus()
		if ( dragFrom and target and target.invSlot and target.invSlot ~= dragFrom ) then
			Send("SWAP:" .. (dragFrom - 1) .. ":" .. (target.invSlot - 1))
		end
		dragFrom = nil
	end)
	b:SetScript("OnEnter", function(self)
		local slot = inv.slots[self.invSlot]
		if ( not slot ) then
			return
		end
		local item = I.ITEMS[slot.code] or {}
		local extra = {}
		if ( item.usable ) then table.insert(extra, "Left-click: use") end
		if ( shop and item.sellable ) then
			local price = (item.cost or 0) / 2
			if ( (item.uses or 0) > 0 ) then price = price * math.min(slot.charges, item.uses) / item.uses end
			table.insert(extra, string.format("Right-click: sell for %d gold", math.floor(price)))
		end
		table.insert(extra, "Shift-right-click: drop")
		ItemTooltip(self, slot.code, extra)
	end)
	b:SetScript("OnLeave", GameTooltip_Hide)
	inventory.buttons[i] = b
end

local function DrawInventory()
	inventory.gold:SetText(string.format("|TInterface\\MoneyFrame\\UI-GoldIcon:14:14:0:0|t %d", inv.gold))
	for i, b in ipairs(inventory.buttons) do
		local slot = inv.slots[i]
		if ( slot ) then
			b.icon:SetTexture(ItemIcon(slot.code))
			local item = I.ITEMS[slot.code]
			b.text:SetText((item and (item.uses or 0) > 0) and slot.charges or "")
			if ( slot.cd > 0 ) then
				CooldownFrame_SetTimer(b.cooldown, GetTime(), slot.cd, 1)
			else
				b.cooldown:Hide()
			end
		else
			b.icon:SetTexture(nil)
			b.text:SetText("")
			b.cooldown:Hide()
		end
	end
	inventory:Show()
end

local function OnInventory(rest)
	local f = Split(rest, ":")
	inv.gold = tonumber(f[1]) or 0
	inv.slots = {}
	for i = 1, 6 do
		local s = f[i + 1]
		if ( s and s ~= "-" ) then
			local p = Split(s, ",")
			inv.slots[i] = { code = p[1], charges = tonumber(p[2]) or 0, cd = tonumber(p[3]) or 0 }
		end
	end
	DrawInventory()
end

-- --------------------------------------------------------------- the shop card

local shopCard = CreateFrame("Frame", "CENTURION_BalinShop", UIParent)
shopCard:SetWidth(4 * 44 + 24)
shopCard:SetHeight(3 * 44 + 56)
shopCard:SetPoint("BOTTOMLEFT", inventory, "BOTTOMRIGHT", 4, 0)
Backdrop(shopCard)
shopCard:Hide()
shopCard:EnableMouse(true)
tinsert(UISpecialFrames, "CENTURION_BalinShop")
shopCard:SetScript("OnHide", function() shop = nil end)

shopCard.title = shopCard:CreateFontString(nil, "OVERLAY", "GameFontNormal")
shopCard.title:SetPoint("TOP", 0, -12)
shopCard.close = CreateFrame("Button", nil, shopCard, "UIPanelCloseButton")
shopCard.close:SetPoint("TOPRIGHT", -2, -2)
shopCard.hint = shopCard:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
shopCard.hint:SetPoint("BOTTOM", 0, 10)
shopCard.hint:SetText("Click to buy. Right-click your items to sell.")

shopCard.buttons = {}
for i = 1, 12 do
	local b = IconButton(shopCard, 40)
	local col, row = (i - 1) % 4, math.floor((i - 1) / 4)
	b:SetPoint("TOPLEFT", 12 + col * 44, -32 - row * 44)
	b:SetScript("OnClick", function(self)
		if ( self.code ) then
			Send("BUY:" .. self.code)
		end
	end)
	b:SetScript("OnEnter", function(self)
		if ( not self.code ) then
			return
		end
		local item = I.ITEMS[self.code] or {}
		local afford = inv.gold >= (item.cost or 0)
		ItemTooltip(self, self.code, { string.format("%sCost: %d gold|r", afford and "|cffffffff" or "|cffff2020", item.cost or 0) })
	end)
	b:SetScript("OnLeave", GameTooltip_Hide)
	shopCard.buttons[i] = b
end

local function DrawShop()
	local s = shop and I and I.SHOPS[shop]
	if ( not s ) then
		shopCard:Hide()
		return
	end
	shopCard.title:SetText(s.name)
	for i, b in ipairs(shopCard.buttons) do
		local code = s.items[i]
		b.code = code
		if ( code ) then
			local item = I.ITEMS[code] or {}
			b.icon:SetTexture(ItemIcon(code))
			b.icon:SetVertexColor(1, 1, 1)
			if ( inv.gold < (item.cost or 0) ) then b.icon:SetVertexColor(0.5, 0.5, 0.5) end
			b.text:SetText(item.cost or "")
			b:Show()
		else
			b:Hide()
		end
	end
	shopCard:Show()
end

-- --------------------------------------------------------------- the scoreboard and the boss bar
-- WC3's multiboard "Points from Kills, XP, Gold" (top right; click the title to fold it) and its
-- leaderboard bar for the Balrog / Urzul. The server sends BOARD and one BROW per player every few seconds.

local scores = CreateFrame("Frame", "CENTURION_BalinScores", UIParent)
scores:SetWidth(326)
scores:SetHeight(60)
scores:SetPoint("TOPRIGHT", UIParent, "TOPRIGHT", -200, -200)
Backdrop(scores)
scores:Hide()
scores:EnableMouse(true)
scores:SetMovable(true)
scores:RegisterForDrag("LeftButton")
scores:SetScript("OnDragStart", scores.StartMoving)
scores:SetScript("OnDragStop", scores.StopMovingOrSizing)

scores.title = CreateFrame("Button", nil, scores)
scores.title:SetPoint("TOPLEFT", 10, -8)
scores.title:SetPoint("TOPRIGHT", -10, -8)
scores.title:SetHeight(16)
scores.title.text = scores.title:CreateFontString(nil, "OVERLAY", "GameFontNormal")
scores.title.text:SetAllPoints()
scores.title.text:SetText("Points from Kills, XP, Gold")
scores.title:SetScript("OnClick", function()
	scores.folded = not scores.folded
	scores:Layout()
end)

local COLUMNS = { { "Player", 86, "LEFT" }, { "Hero", 62, "LEFT" }, { "Lv", 22, "RIGHT" }, { "Kills", 38, "RIGHT" },
	{ "Tries", 34, "RIGHT" }, { "Gold", 60, "RIGHT" } }
scores.lines = {}
local function ScoreLine(index)
	local line = scores.lines[index]
	if ( line ) then
		return line
	end
	line = {}
	local x = 12
	for c, col in ipairs(COLUMNS) do
		local fs = scores:CreateFontString(nil, "OVERLAY", index == 1 and "GameFontNormalSmall" or "GameFontHighlightSmall")
		fs:SetWidth(col[2])
		fs:SetJustifyH(col[3])
		fs:SetPoint("TOPLEFT", x, -26 - (index - 1) * 14)
		x = x + col[2]
		line[c] = fs
	end
	scores.lines[index] = line
	return line
end
local header = ScoreLine(1)
for c, col in ipairs(COLUMNS) do header[c]:SetText(col[1]) end

scores.progress = scores:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
scores.progress:SetJustifyH("LEFT")
scores.deathBar = CreateFrame("StatusBar", nil, scores)
scores.deathBar:SetHeight(10)
scores.deathBar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
scores.deathBar:SetMinMaxValues(0, 100)
scores.deathBar.bg = scores.deathBar:CreateTexture(nil, "BACKGROUND")
scores.deathBar.bg:SetAllPoints()
scores.deathBar.bg:SetTexture(0, 0, 0, 0.6)
scores.deathBar.text = scores:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")

local boardData = { count = 0 }

function scores:Layout()
	local rows = self.folded and 0 or boardData.count
	for i, line in ipairs(self.lines) do
		for _, fs in ipairs(line) do
			if ( not self.folded and i <= rows + 1 ) then fs:Show() else fs:Hide() end
		end
	end
	if ( self.folded ) then
		self.progress:Hide()
		self.deathBar:Hide()
		self.deathBar.text:Hide()
		self:SetHeight(32)
		return
	end
	local y = -26 - (rows + 1) * 14 - 4
	self.progress:ClearAllPoints()
	self.progress:SetPoint("TOPLEFT", 12, y)
	self.progress:Show()
	self.deathBar.text:ClearAllPoints()
	self.deathBar.text:SetPoint("TOPLEFT", 12, y - 28)
	self.deathBar.text:Show()
	self.deathBar:ClearAllPoints()
	self.deathBar:SetPoint("TOPLEFT", 82, y - 30)
	self.deathBar:SetPoint("RIGHT", -12, 0)
	self.deathBar:Show()
	self:SetHeight(-y + 50)
end

local bossBar = CreateFrame("StatusBar", "CENTURION_BalinBossBar", UIParent)
bossBar:SetWidth(260)
bossBar:SetHeight(18)
bossBar:SetPoint("TOP", UIParent, "TOP", 0, -90)
bossBar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
bossBar:SetStatusBarColor(0.8, 0.1, 0.1)
bossBar:SetMinMaxValues(0, 100)
bossBar.bg = bossBar:CreateTexture(nil, "BACKGROUND")
bossBar.bg:SetAllPoints()
bossBar.bg:SetTexture(0, 0, 0, 0.6)
bossBar.text = bossBar:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
bossBar.text:SetPoint("CENTER")
bossBar:Hide()

local function OnBoard(rest)
	-- BOARD:<checkpoints>:<of>:<side paths>:<of>:<death rate %>:<boss health %>:<boss name>
	local f = Split(rest, ":")
	scores.progress:SetText(string.format("%s / %s Checkpoint reached\n%s / %s Side paths cleared",
		f[1] or 0, f[2] or 6, f[3] or 0, f[4] or 10))
	local rate = tonumber(f[5]) or 0
	scores.deathBar:SetValue(rate)
	if ( rate >= 50 ) then scores.deathBar:SetStatusBarColor(0.9, 0.1, 0.1)
	elseif ( rate >= 25 ) then scores.deathBar:SetStatusBarColor(0.9, 0.7, 0.1)
	else scores.deathBar:SetStatusBarColor(0.1, 0.8, 0.1) end
	scores.deathBar.text:SetText("Death rate")
	local boss = table.concat({ select(7, unpack(f)) }, ":")
	if ( boss ~= "" ) then
		bossBar:SetValue(tonumber(f[6]) or 0)
		bossBar.text:SetText(string.format("%s  %s%%", boss, f[6] or 0))
		bossBar:Show()
	else
		bossBar:Hide()
	end
	scores:Show()
	scores:Layout()
end

local function OnBoardRow(rest)
	-- BROW:<row>:<rows>:<player>:<tries left, -1 out>:<hero code>,<level>,<kills>,<gold earned>
	local f = Split(rest, ":")
	local index, count = tonumber(f[1]) or 1, tonumber(f[2]) or 1
	local p = Split(f[5] or "", ",")
	boardData.count = count
	local line = ScoreLine(index + 1)
	local hero = D.HEROES[p[1] or ""]
	local tries = tonumber(f[4]) or 0
	line[1]:SetText(f[3] or "")
	line[2]:SetText(hero and hero.name or "-")
	line[3]:SetText(p[2] or "")
	line[4]:SetText(p[3] or "")
	line[5]:SetText(tries < 0 and "|cffff2020out|r" or tostring(tries))
	line[6]:SetText(p[4] or "")
	scores:Layout()
end

-- --------------------------------------------------------------- the server's lines

local function OnState(rest)
	local f = Split(rest, ":")
	local learned = {}
	for _, v in ipairs(Split(f[7] or "", ",")) do
		table.insert(learned, tonumber(v) or 0)
	end
	state = {
		code = f[1], level = tonumber(f[2]) or 1, xp = tonumber(f[3]) or 0, xpLevel = tonumber(f[4]) or 0,
		xpNext = tonumber(f[5]) or 1, points = tonumber(f[6]) or 0, learned = learned,
		str = tonumber(f[8]) or 0, agi = tonumber(f[9]) or 0, int = tonumber(f[10]) or 0,
		bonus = tonumber(f[11]) or 0, dmgMin = tonumber(f[14]) or 0, dmgMax = tonumber(f[15]) or 0,
		armor = tonumber(f[16]) or 0, canRepick = f[17] == "1",
	}
	picker:Hide()
	board:Hide()
	DrawConsole()
	WowXpBar(state.level)
	if ( learn:IsShown() ) then DrawLearn() end
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:RegisterEvent("PLAYER_ALIVE")
events:RegisterEvent("PLAYER_UNGHOST")
events:SetScript("OnEvent", function(self, event, prefix, message)
	if ( event == "PLAYER_ALIVE" or event == "PLAYER_UNGHOST" ) then
		-- Back up at the checkpoint: the question is settled, answered or not.
		StaticPopup_Hide("CENTURION_BALIN_DEATH")
		return
	end
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		-- Into the run (or a relog in it): ask for the hero; anywhere else, nothing shows.
		state = nil
		console:Hide()
		learn:Hide()
		picker:Hide()
		board:Hide()
		inventory:Hide()
		shopCard:Hide()
		scores:Hide()
		bossBar:Hide()
		WowXpBar(nil)
		StaticPopup_Hide("CENTURION_BALIN_DEATH")
		CenturionWarFog("X")
		if ( GetRealZoneText() == "Balin's Tomb" or select(2, IsInInstance()) == "pvp" ) then
			Send("STATE")
			Send("FOG")
		end
		return
	end
	if ( prefix ~= "CCGAME" or type(message) ~= "string" or string.sub(message, 1, #PREFIX) ~= PREFIX ) then
		return
	end
	local line = string.sub(message, #PREFIX + 1)
	local verb, rest = string.match(line, "^([A-Z]+):?(.*)$")
	if ( verb == "STATE" ) then
		OnState(rest)
	elseif ( verb == "NONE" ) then
		state = nil
		console:Hide()
		learn:Hide()
		WowXpBar(nil)
	elseif ( verb == "FOG" ) then
		CenturionWarFog(rest)
	elseif ( verb == "INFO" ) then
		ShowInfo(rest)
	elseif ( verb == "PICKER" ) then
		ShowPicker(rest)
	elseif ( verb == "LEARN" ) then
		if ( state ) then
			DrawLearn()
			learn:Show()
		end
	elseif ( verb == "LEVELUP" ) then
		RaidNotice_AddMessage(RaidBossEmoteFrame, "Level " .. rest, ChatTypeInfo["SYSTEM"])
		PlaySoundFile("Sound\\Interface\\LevelUp.wav")
	elseif ( verb == "DEATH" ) then
		StaticPopup_Show("CENTURION_BALIN_DEATH")
	elseif ( verb == "INV" ) then
		OnInventory(rest)
		if ( shopCard:IsShown() ) then DrawShop() end
	elseif ( verb == "BOARD" ) then
		OnBoard(rest)
	elseif ( verb == "BROW" ) then
		OnBoardRow(rest)
	elseif ( verb == "SHOP" ) then
		shop = rest
		DrawShop()
	elseif ( verb == "ERR" ) then
		UIErrorsFrame:AddMessage(rest, 1.0, 0.1, 0.1, 1.0)
		if ( rest == "No shop in range." ) then shopCard:Hide() end
	end
end)

-- The fog of war on the world map and on the zone map (Shift-M): the client's picture of the darkness
-- (CenturionWarFogMap) lies over the map's own pictures and under everything that marks a place.
-- It stays solid on a zone map made see-through, or the halls nobody has found would shine through it.
local function FogOverMap(map, tile)
	local dark = map:CreateTexture(nil, "ARTWORK")
	dark:SetPoint("TOPLEFT", tile)
	dark:Hide()
	CreateFrame("Frame", nil, map):SetScript("OnUpdate", function()
		local left, right, top, bottom = CenturionWarFogMap(dark)
		if ( left ) then
			-- twelve tiles of 256 pixels hold a picture of 1002 x 668
			dark:SetWidth(tile:GetWidth() * 1002 / 256)
			dark:SetHeight(tile:GetHeight() * 668 / 256)
			dark:SetTexCoord(left, right, top, bottom)
			dark:Show()
		else
			dark:Hide()
		end
	end)
end

if ( CenturionWarFogMap ) then
	FogOverMap(WorldMapDetailFrame, WorldMapDetailTile1)
	local waiting = CreateFrame("Frame")
	local function ZoneMap()
		if ( BattlefieldMinimap ) then
			waiting:UnregisterAllEvents()
			FogOverMap(BattlefieldMinimap, BattlefieldMinimap1)
		end
	end
	waiting:SetScript("OnEvent", ZoneMap)
	waiting:RegisterEvent("ADDON_LOADED")
	ZoneMap()
end
