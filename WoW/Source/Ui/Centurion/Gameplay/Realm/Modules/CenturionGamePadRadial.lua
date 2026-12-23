-- CenturionGamePadRadial.lua - WoW Forever's gamepad radial menu on the 3.3.5 API.
--
-- Rebuilt from Forever's Blizzard_GamePad\UI\Radials\GamepadRadial.lua / .xml:
-- eight segments round a wheel, three pages (LB / RB), the default one in the
-- middle. Push the right stick toward a segment to highlight it and let the
-- stick go back to the middle to pick it; a right stick click cancels the
-- highlight. B goes back to the main pages or closes; Start closes. The D-pad
-- runs the context actions under the wheel: up = the emotes page, down = sit /
-- stand.
--
-- Start opens it (GamePad.cpp sends the START press here, as
-- CenturionGamePadRadial_MenuButton, whenever Start is bound to the game menu
-- or to RADIAL) unless something is open that the game menu key would close
-- first: then that runs as before. The menu's own "Game Menu" segment opens
-- the game menu.
--
-- While it is shown this file sets the CVar gamepadRadial to 1, and the
-- client sends every controller button here (CenturionGamePadRadial_Press)
-- and the right stick (CenturionGamePadRadial_Stick) instead of to their
-- bindings and the camera. The left stick still moves the character.
--
-- Art: CenturionGamePadRadialArt, built from Forever's client by tc-lplus
-- clientedits/mados/build_gamepad_radial_art.py (Media\Interface\Centurion\GamePadRadial).

local ART = CenturionGamePadRadialArt;
local MEDIA = "Interface\\Centurion\\GamePadRadial\\";

local SEGMENT_COUNT = 8;
local SEGMENT_ANGLE = 360 / SEGMENT_COUNT;
local HIGHLIGHT_DISTANCE = 150;
local ICON_DISTANCE = 50;
local ICON_SIZE = 57;
local DEFAULT_PAGE_INDEX = 2;

local function SetArt(texture, name, sized)
	local a = ART[name];
	if ( not a ) then
		texture:Hide();
		return;
	end
	texture:SetTexture(MEDIA .. a[1]);
	texture:SetTexCoord(a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7]);
	if ( sized ) then
		texture:SetWidth(a[8]);
		texture:SetHeight(a[9]);
	end
end

local function ShowIf(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

local function IsSony()
	local ok, value = pcall(GetCVar, "gamepadDualSense");
	return ok and value == "1";
end

local function SetGlyph(texture, button)
	SetArt(texture, (IsSony() and "PS" or "Xbox") .. button);
end

local function Shown(name)
	local frame = _G[name];
	return frame and frame:IsShown() and true or false;
end

local function Call(name, ...)
	local f = _G[name];
	if ( type(f) == "function" ) then
		f(...);
		return true;
	end
	return false;
end

-- ------------------------------------------------------------ segments
-- { label, icon (Icons.tga name), action, isOpen, isEnabled }
local function Segment(label, icon, action, isOpen, isEnabled)
	return { label = label, icon = icon, action = action, isOpen = isOpen, isEnabled = isEnabled };
end

local function OpenInterfaceOptions(panel)
	if ( panel and InterfaceOptionsFrame_OpenToCategory ) then
		-- the first call only opens the frame when it has never been shown
		InterfaceOptionsFrame_OpenToCategory(panel);
		InterfaceOptionsFrame_OpenToCategory(panel);
	end
end

local OPTIONS = {
	bags = Segment("Bags", "bags", function() ToggleBackpack(); end,
		function() return IsBagOpen and IsBagOpen(0) and true or false; end),
	questlog = Segment("Quest Log", "questlog",
		function() if ( not Call("ToggleQuestLog") ) then ToggleFrame(QuestLogFrame); end end,
		function() return Shown("QuestLogFrame"); end),
	character = Segment("Character", "character", function() ToggleCharacter("PaperDollFrame"); end,
		function() return Shown("CharacterFrame"); end),
	talents = Segment("Talents", "talents", function() ToggleTalentFrame(); end,
		function() return Shown("PlayerTalentFrame"); end,
		function() return (UnitLevel("player") or 0) >= 10; end),
	map = Segment("World Map", "fullmap", function() ToggleFrame(WorldMapFrame); end,
		function() return Shown("WorldMapFrame"); end),
	chat = Segment("Chat", "chat", function() ChatFrame_OpenChat(""); end),
	menu = Segment("Game Menu", "gamemenu", function()
		if ( not GameMenuFrame:IsShown() ) then
			PlaySound("igMainMenuOpen");
			ShowUIPanel(GameMenuFrame);
		end
	end),
	spellbook = Segment("Spellbook", "spellbook", function() ToggleSpellBook(BOOKTYPE_SPELL); end,
		function() return Shown("SpellBookFrame"); end),

	lfd = Segment("Dungeon Finder", "groupfinder", function() Call("ToggleLFDParentFrame"); end,
		function() return Shown("LFDParentFrame"); end,
		function() return (UnitLevel("player") or 0) >= 15; end),
	macros = Segment("Macros", "macros", function()
		if ( MacroFrame and MacroFrame:IsShown() ) then HideUIPanel(MacroFrame); else ShowMacroFrame(); end
	end, function() return Shown("MacroFrame"); end),
	controller = Segment("Controller", "controllermap", function()
		OpenInterfaceOptions(CenturionGamePadButtonsPanel);
	end, function() return Shown("InterfaceOptionsFrame"); end),
	guild = Segment("Guild", "guild", function() Call("ToggleGuildFrame"); end,
		function() return Shown("GuildFrame") or (Shown("FriendsFrame") and FriendsFrame.selectedTab == 3); end,
		function() return IsInGuild(); end),
	social = Segment("Social", "social", function() ToggleFriendsFrame(1); end,
		function() return Shown("FriendsFrame"); end),
	raid = Segment("Raid", "group", function()
		if ( not Call("ToggleRaidFrame") ) then ToggleFriendsFrame(4); end
	end),
	tracking = Segment("Tracking", "minimapsettings", function()
		if ( MiniMapTrackingDropDown ) then
			ToggleDropDownMenu(1, nil, MiniMapTrackingDropDown, "MiniMapTracking", 0, -5);
		end
	end),
	pets = Segment("Pets & Mounts", "collections", function() ToggleCharacter("PetPaperDollFrame"); end,
		function() return Shown("PetPaperDollFrame"); end),

	time = Segment("Clock", "stopwatch", function() Call("TimeManager_Toggle"); end,
		function() return Shown("TimeManagerFrame"); end),
	calendar = Segment("Calendar", "calendar", function()
		if ( not Call("Calendar_Toggle") ) then
			Call("GameTimeFrame_OnClick", GameTimeFrame);
		end
	end, function() return Shown("CalendarFrame"); end),
	pvp = Segment("PvP", "PvP", function() Call("TogglePVPFrame"); end,
		function() return Shown("PVPParentFrame") or Shown("PVPFrame"); end),
};

-- Forever: counter-clockwise from east
local MAIN_PAGES = {
	{ buttons = { "lfd", "macros", "controller", "guild", "social", "raid", "tracking", "pets" } },
	{ buttons = { "bags", "questlog", "character", "talents", "map", "chat", "menu", "spellbook" } },
	{ buttons = { "time", "calendar", nil, nil, "pvp", nil, nil, nil } },
};

local function Emote(label, token)
	return Segment(label, "emote", function() DoEmote(token); end);
end

local EMOTE_PAGE = {
	header = "Emotes",
	buttons = {
		Emote("Dance", "DANCE"), Emote("Point", "POINT"), Emote("Wave", "WAVE"), Emote("Kneel", "KNEEL"),
		Emote("Train", "TRAIN"), Emote("Chicken", "CHICKEN"), Emote("Angry", "ANGRY"), Emote("Cheer", "CHEER"),
	},
};

-- ------------------------------------------------------------ frame
local Radial = CreateFrame("Frame", "CenturionGamePadRadial", UIParent);
Radial:SetFrameStrata("DIALOG");
Radial:SetWidth(400);
Radial:SetHeight(590);
Radial:SetPoint("CENTER", UIParent, "CENTER", 312, 0);
Radial:EnableMouse(false);
Radial:Hide();

Radial.Background = Radial:CreateTexture(nil, "BACKGROUND");
SetArt(Radial.Background, "WheelBg", true);
Radial.Background:SetPoint("CENTER", Radial, "CENTER", 0, 10);

Radial.HeaderText = Radial:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge");
Radial.HeaderText:SetPoint("BOTTOM", Radial, "TOP", 0, 25);
Radial.HeaderText:SetTextColor(1, 1, 1);

Radial.PageIndicatorBackground = Radial:CreateTexture(nil, "BORDER");
SetArt(Radial.PageIndicatorBackground, "TopText", true);
Radial.PageIndicatorBackground:SetPoint("TOP", Radial.HeaderText, "BOTTOM", 0, 4);

Radial.pageIndicators = {};
for i = 1, 3 do
	local dot = Radial:CreateTexture(nil, "OVERLAY");
	dot:SetWidth(15);
	dot:SetHeight(15);
	Radial.pageIndicators[i] = dot;
end
Radial.pageIndicators[2]:SetPoint("TOP", Radial.HeaderText, "BOTTOM", 0, -24);
Radial.pageIndicators[1]:SetPoint("RIGHT", Radial.pageIndicators[2], "LEFT", -5, 0);
Radial.pageIndicators[3]:SetPoint("LEFT", Radial.pageIndicators[2], "RIGHT", 5, 0);

Radial.PageLeftPrompt = Radial:CreateTexture(nil, "OVERLAY");
Radial.PageLeftPrompt:SetWidth(26);
Radial.PageLeftPrompt:SetHeight(26);
Radial.PageLeftPrompt:SetPoint("RIGHT", Radial.pageIndicators[1], "LEFT", -3, -2);
Radial.PageRightPrompt = Radial:CreateTexture(nil, "OVERLAY");
Radial.PageRightPrompt:SetWidth(26);
Radial.PageRightPrompt:SetHeight(26);
Radial.PageRightPrompt:SetPoint("LEFT", Radial.pageIndicators[3], "RIGHT", 3, -2);

-- the selected / disabled wedges are baked per segment (rotated), so each
-- segment has its own disabled texture and the highlight switches art
Radial.SegmentHighlight = Radial:CreateTexture(nil, "ARTWORK");
Radial.SegmentHighlight:Hide();

local function SegmentOffset(index)
	local radians = math.rad((index - 1) * SEGMENT_ANGLE);
	return math.cos(radians), math.sin(radians);
end

local TEXT_ANCHORS = {
	{ 60, 0 }, { 30, 45 }, { 0, 60 }, { -30, 45 }, { -60, 0 }, { -30, -45 }, { 0, -60 }, { 30, -45 },
};

Radial.SegmentList = {};
for index = 1, SEGMENT_COUNT do
	local cx, cy = SegmentOffset(index);
	local segment = CreateFrame("Frame", nil, Radial);
	segment:SetWidth(60);
	segment:SetHeight(60);
	segment:SetPoint("CENTER", Radial.Background, "CENTER", cx * HIGHLIGHT_DISTANCE, cy * HIGHLIGHT_DISTANCE);
	segment:EnableMouse(false);
	segment.index = index;

	segment.SegmentDisabled = Radial:CreateTexture(nil, "BORDER");
	SetArt(segment.SegmentDisabled, "Disabled" .. index, true);
	segment.SegmentDisabled:SetPoint("CENTER", Radial.Background, "CENTER", cx * HIGHLIGHT_DISTANCE, cy * HIGHLIGHT_DISTANCE);
	segment.SegmentDisabled:Hide();

	segment.SegmentIcon = segment:CreateTexture(nil, "OVERLAY");
	segment.IconLabel = segment:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	segment.IconLabel:SetWidth(80);
	segment.IconLabel:SetHeight(40);
	segment.IconLabel:SetJustifyH("CENTER");
	segment.IconLabel:SetJustifyV("MIDDLE");

	Radial.SegmentList[index] = segment;
end

-- the context actions under the wheel (D-pad)
local Context = CreateFrame("Frame", nil, Radial);
Context:SetPoint("TOPLEFT", Radial, "BOTTOMLEFT", 0, 0);
Context:SetPoint("BOTTOMRIGHT", Radial, "BOTTOMRIGHT", 0, -10);
Context:EnableMouse(false);
Radial.ContextActionSelector = Context;

Context.Background = Context:CreateTexture(nil, "BACKGROUND");
SetArt(Context.Background, "BottomText", true);
Context.Background:SetPoint("CENTER");

local CONTEXT_BUTTONS = {
	DPADUP = { x = 0, y = 30 },
	DPADRIGHT = { x = 100, y = 0 },
	DPADDOWN = { x = 0, y = -30 },
	DPADLEFT = { x = -100, y = 0 },
};
Context.indicators = {};
for button, pos in pairs(CONTEXT_BUTTONS) do
	local indicator = CreateFrame("Frame", nil, Context);
	indicator:SetWidth(20);
	indicator:SetHeight(20);
	indicator:SetPoint("CENTER", Context, "CENTER", pos.x, pos.y);
	indicator.Highlight = indicator:CreateTexture(nil, "ARTWORK");
	SetArt(indicator.Highlight, "OptionHighlight");
	indicator.Highlight:SetWidth(100);
	indicator.Highlight:SetHeight(20);
	indicator.Highlight:SetPoint("CENTER", (button == "DPADRIGHT" and -45) or (button == "DPADLEFT" and 45) or 0, 0);
	indicator.Highlight:Hide();
	indicator.Glyph = indicator:CreateTexture(nil, "OVERLAY");
	indicator.Glyph:SetWidth(22);
	indicator.Glyph:SetHeight(22);
	indicator.Label = indicator:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	if ( button == "DPADRIGHT" ) then
		indicator.Glyph:SetPoint("RIGHT", indicator, "LEFT", 0, 0);
		indicator.Label:SetPoint("LEFT", indicator, "LEFT", 0, 0);
		indicator.Label:SetJustifyH("LEFT");
	elseif ( button == "DPADLEFT" ) then
		indicator.Glyph:SetPoint("LEFT", indicator, "RIGHT", 0, 0);
		indicator.Label:SetPoint("RIGHT", indicator, "RIGHT", 0, 0);
		indicator.Label:SetJustifyH("RIGHT");
	else
		indicator.Label:SetPoint("CENTER");
		indicator.Glyph:SetPoint("RIGHT", indicator.Label, "LEFT", -4, 0);
	end
	indicator.button = button;
	indicator:Hide();
	Context.indicators[button] = indicator;
end

local DEFAULT_CONTEXT = {
	DPADUP = { label = "Emotes", action = function() Radial:ActivateRadial(EMOTE_PAGE); end },
	DPADDOWN = { label = "Toggle Sit", action = function()
		RunBinding("SITORSTAND");
		RunBinding("SITORSTAND", "up");
	end },
};

function Context:SetMenuOptions(options)
	self.options = options or DEFAULT_CONTEXT;
	for button, indicator in pairs(self.indicators) do
		local option = self.options[button];
		if ( option ) then
			indicator.Label:SetText(option.label);
			SetGlyph(indicator.Glyph, button);
			indicator.Highlight:Hide();
			indicator:Show();
		else
			indicator:Hide();
		end
	end
	self.isDown = {};
end

function Context:OnButton(button, down)
	if ( not down and not self.isDown[button] ) then
		return;
	end
	self.isDown[button] = down;
	local option = self.options[button];
	if ( option ) then
		ShowIf(self.indicators[button].Highlight, down);
		if ( not down ) then
			option.action();
		end
	end
end

-- ------------------------------------------------------------ segment handlers
local function IsEnabled(handler)
	return handler and handler.action and (not handler.isEnabled or handler.isEnabled()) and true or false;
end

local function UpdateIcon(segment)
	local handler = segment.handler;
	if ( not handler ) then
		return;
	end
	local enabled = IsEnabled(handler);
	local name = "Icon_" .. handler.icon;
	if ( not enabled ) then
		name = ART[name .. "Disabled"] and (name .. "Disabled") or (handler.icon == "PvP" and "Icon_PvPOff") or name;
	elseif ( handler.isOpen and handler.isOpen() and ART[name .. "Down"] ) then
		name = name .. "Down";
	end
	local a = ART[name];
	local icon = segment.SegmentIcon;
	local distance = ICON_DISTANCE;
	if ( a ) then
		SetArt(icon, name);
		local scale = math.min(ICON_SIZE / a[8], ICON_SIZE / a[9]);
		icon:SetWidth(a[8] * scale);
		icon:SetHeight(a[9] * scale);
		if ( handler.icon == "emote" ) then
			icon:SetWidth(38);
			icon:SetHeight(38);
			distance = 20;
		end
	end
	local cx, cy = SegmentOffset(segment.index);
	icon:ClearAllPoints();
	icon:SetPoint("CENTER", segment, "CENTER", -distance * cx, -distance * cy);
	local anchor = TEXT_ANCHORS[segment.index];
	segment.IconLabel:ClearAllPoints();
	segment.IconLabel:SetPoint("CENTER", icon, "CENTER", anchor[1], anchor[2]);
	if ( enabled ) then
		segment.IconLabel:SetTextColor(NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b);
	else
		segment.IconLabel:SetTextColor(0.5, 0.5, 0.5);
	end
	ShowIf(segment.SegmentDisabled, not enabled);
end

local function SetHandler(segment, handler)
	segment.handler = handler;
	if ( not handler ) then
		segment:Hide();
		segment.SegmentDisabled:Hide();
		return;
	end
	segment.IconLabel:SetText(handler.label);
	UpdateIcon(segment);
	segment:Show();
end

local function Trigger(segment)
	local handler = segment.handler;
	if ( not handler ) then
		return false;
	end
	if ( IsEnabled(handler) ) then
		local ok, result = pcall(handler.action);
		if ( not ok ) then
			UIErrorsFrame:AddMessage(handler.label .. ": " .. tostring(result), 1, 0.1, 0.1, 1);
		end
		UpdateIcon(segment);
		return result ~= false;
	end
	UIErrorsFrame:AddMessage("That is not available right now.", 1, 0.1, 0.1, 1);
	return false;
end

-- ------------------------------------------------------------ radial
function Radial:ActivateRadial(page)
	if ( type(page) == "number" ) then
		if ( page <= 0 or page > #MAIN_PAGES ) then
			return;
		end
		self.currentMainMenuPageIndex = page;
		page = MAIN_PAGES[page];
	else
		self.currentMainMenuPageIndex = nil;
		for i, p in ipairs(MAIN_PAGES) do
			if ( p == page ) then
				self.currentMainMenuPageIndex = i;
			end
		end
	end

	local paging = self.currentMainMenuPageIndex ~= nil;
	for i, dot in ipairs(self.pageIndicators) do
		SetArt(dot, i == self.currentMainMenuPageIndex and "DotActive" or "DotInactive");
		ShowIf(dot, paging);
	end
	ShowIf(self.PageLeftPrompt, paging);
	ShowIf(self.PageRightPrompt, paging);
	ShowIf(self.PageIndicatorBackground, paging);
	self.HeaderText:SetText(page.header or "Main Menu");

	self.currentPage = page;
	for index, segment in ipairs(self.SegmentList) do
		local handler = page.buttons[index];
		if ( type(handler) == "string" ) then
			handler = OPTIONS[handler];
		end
		SetHandler(segment, handler);
	end
	if ( self.currentIndex ~= 0 ) then
		local index = self.currentIndex;
		self.currentIndex = 0;
		self:BeginSelection(index);
	end
end

function Radial:NextPage()
	local current = self.currentMainMenuPageIndex;
	if ( current ) then
		self:ActivateRadial(current == #MAIN_PAGES and 1 or current + 1);
		PlaySound("igAbiliityPageTurn");
	end
end

function Radial:PreviousPage()
	local current = self.currentMainMenuPageIndex;
	if ( current ) then
		self:ActivateRadial(current == 1 and #MAIN_PAGES or current - 1);
		PlaySound("igAbiliityPageTurn");
	end
end

function Radial:ActivateMainMenuOrExit()
	if ( self.currentMainMenuPageIndex ) then
		self:Hide();
	else
		self:ActivateRadial(DEFAULT_PAGE_INDEX);
	end
end

function Radial:BeginSelection(index)
	local segment = self.SegmentList[index];
	if ( self.currentIndex ~= index ) then
		self.currentIndex = index;
		local cx, cy = SegmentOffset(index);
		SetArt(self.SegmentHighlight, "Selected" .. index, true);
		self.SegmentHighlight:ClearAllPoints();
		self.SegmentHighlight:SetPoint("CENTER", self.Background, "CENTER", cx * HIGHLIGHT_DISTANCE, cy * HIGHLIGHT_DISTANCE);
		self.SegmentHighlight:SetDesaturated(segment.handler and not IsEnabled(segment.handler));
		self.SegmentHighlight:Show();
		PlaySound("igMainMenuOptionCheckBoxOn");
	end
	if ( segment.handler and segment.handler.icon == "gamemenu" ) then
		GameTooltip:SetOwner(segment, "ANCHOR_RIGHT");
		GameTooltip:SetText("Game Menu", 1, 1, 1);
		GameTooltip:Show();
	elseif ( GameTooltip:IsOwned(self.SegmentList[index]) ) then
		GameTooltip:Hide();
	end
end

function Radial:EndSelection()
	if ( self.currentIndex == 0 ) then
		return;
	end
	if ( GameTooltip:IsOwned(self.SegmentList[self.currentIndex]) ) then
		GameTooltip:Hide();
	end
	self.currentIndex = 0;
	self.SegmentHighlight:Hide();
end

function Radial:CancelSelection()
	self.isCancelled = true;
	self:EndSelection();
end

-- Forever's ProcessInput: push past 0.5 to highlight, back under 0.2 to pick
function Radial:ProcessInput(x, y)
	local deadzoneSq = 0.04;
	local thresholdSq = 0.25;
	local distanceSq = x * x + y * y;

	if ( self.isCancelled ) then
		if ( distanceSq > deadzoneSq ) then
			return;
		end
		self.isCancelled = false;
	end

	if ( distanceSq < deadzoneSq and self.currentIndex ~= 0 ) then
		local segment = self.SegmentList[self.currentIndex];
		local empty = not segment.handler;
		self:EndSelection();
		if ( not empty and Trigger(segment) ) then
			self:Hide();
		end
	elseif ( distanceSq > thresholdSq ) then
		local degrees = math.deg(math.atan2(y, x));
		if ( degrees < -SEGMENT_ANGLE / 2 ) then
			degrees = 360 + degrees;
		end
		local index = math.floor(((degrees + SEGMENT_ANGLE) / SEGMENT_ANGLE) + 0.5);
		if ( index > SEGMENT_COUNT ) then
			index = 1;
		end
		if ( index ~= self.currentIndex ) then
			self:BeginSelection(index);
		end
	end
end

local function SetRadialCVar(value)
	pcall(SetCVar, "gamepadRadial", value);
end

Radial:SetScript("OnShow", function(self)
	self.isCancelled = false;
	self.currentIndex = 0;
	SetGlyph(self.PageLeftPrompt, "LB");
	SetGlyph(self.PageRightPrompt, "RB");
	Context:SetMenuOptions(nil);
	self:ActivateRadial(DEFAULT_PAGE_INDEX);
	self.SegmentHighlight:Hide();
	if ( GameMenuFrame:IsShown() ) then
		HideUIPanel(GameMenuFrame);
	end
	SetRadialCVar("1");
	PlaySound("igMainMenuOpen");
end);

Radial:SetScript("OnHide", function(self)
	self:EndSelection();
	SetRadialCVar("0");
	PlaySound("igMainMenuClose");
end);

-- the icons follow their windows while the menu is up
local elapsedSince = 0;
Radial:SetScript("OnUpdate", function(self, elapsed)
	elapsedSince = elapsedSince + elapsed;
	if ( elapsedSince < 0.25 ) then
		return;
	end
	elapsedSince = 0;
	for _, segment in ipairs(self.SegmentList) do
		if ( segment.handler ) then
			UpdateIcon(segment);
		end
	end
end);

-- ------------------------------------------------------------ from GamePad.cpp
function CenturionGamePadRadial_Stick(x, y)
	if ( Radial:IsShown() ) then
		Radial:ProcessInput(tonumber(x) or 0, tonumber(y) or 0);
	end
end

function CenturionGamePadRadial_Press(button, down)
	if ( not Radial:IsShown() ) then
		return;
	end
	down = down == 1 or down == true;
	if ( CONTEXT_BUTTONS[button] ) then
		Context:OnButton(button, down);
	elseif ( not down ) then
		return;
	elseif ( button == "LB" ) then
		Radial:PreviousPage();
	elseif ( button == "RB" ) then
		Radial:NextPage();
	elseif ( button == "B" ) then
		Radial:ActivateMainMenuOrExit();
	elseif ( button == "RS" ) then
		Radial:CancelSelection();
	elseif ( button == "START" ) then
		Radial:Hide();
	end
end

-- Start (the game menu key on the controller): close what is open first, as
-- the game menu key would; with nothing open, the radial menu.
function CenturionGamePadRadial_MenuButton()
	if ( Radial:IsShown() ) then
		Radial:Hide();
		return;
	end
	local ok, menu = pcall(GetCVar, "gamepadMenu");
	if ( (ok and menu == "1") or SpellIsTargeting() or GameMenuFrame:IsShown() ) then
		ToggleGameMenu();
		return;
	end
	Radial:Show();
end

-- a UI reload starts with the menu closed
SetRadialCVar("0");
