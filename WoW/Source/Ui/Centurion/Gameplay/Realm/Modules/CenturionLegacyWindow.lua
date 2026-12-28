-- CenturionLegacyWindow.lua - the Legacy window: its frame, the three side tabs and the reward track.
--
-- Laid out like WoW Forever's Legacy window (920 x 575, side tabs Rewards, Challenges and Trees),
-- written for the 3.3.5 client on top of CenturionLegacyData.lua, with our own art
-- (tc-lplus clientedits/mados/build_legacy_window_art.py). The other two pages are
-- CenturionLegacyChallenges.lua and CenturionLegacyTrees.lua.

local Legacy = CenturionLegacy;
local ART = CenturionLegacyArt;
CenturionLegacyArt = nil;

local MEDIA = "Interface\\Centurion\\Legacy\\";
local WHITE = "Interface\\Buttons\\WHITE8X8";
local WIDTH, HEIGHT = 920, 575;

local UI = {};
CenturionLegacyUI = UI;
UI.MEDIA = MEDIA;
UI.WHITE = WHITE;

UI.GOLD = { 1, 0.82, 0 };
UI.TEXT = { 1, 1, 1 };
UI.DIM = { 0.55, 0.55, 0.55 };
UI.GREEN = { 0.45, 1, 0.45 };
UI.RED = { 1, 0.2, 0.2 };

-- ------------------------------------------------------------------ drawing helpers

function UI.SetArt(texture, name)
	local a = ART[name];
	texture:SetTexture(MEDIA .. a[1]);
	texture:SetTexCoord(a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7]);
	return texture;
end

-- One piece of the sheet, at its own size unless another is given.
function UI.Art(parent, layer, name, width, height)
	local texture = UI.SetArt(parent:CreateTexture(nil, layer), name);
	texture:SetWidth(width or ART[name][8]);
	texture:SetHeight(height or ART[name][9]);
	return texture;
end

-- A piece cut in columns and rows so its edges keep their thickness: `side` and `cap` are the
-- widths and heights that do not stretch. cap = nil makes a strip of three.
local Sliced = {};
Sliced.__index = Sliced;

function Sliced:SetArt(name)
	if ( self.name == name ) then
		return;
	end
	self.name = name;
	local a = ART[name];
	local px = (a[3] - a[2]) / a[8];
	local xs = { a[2], a[2] + self.side * px, a[3] - self.side * px, a[3] };
	local ys = self.cap and { a[4], a[4] + self.cap * px, a[5] - self.cap * px, a[5] } or { a[4], a[5] };
	for row = 1, #ys - 1 do
		for column = 1, 3 do
			local texture = self[(row - 1) * 3 + column];
			texture:SetTexture(MEDIA .. a[1]);
			texture:SetTexCoord(xs[column] / a[6], xs[column + 1] / a[6], ys[row] / a[7], ys[row + 1] / a[7]);
		end
	end
end

function Sliced:Each(method, ...)
	for i = 1, #self do
		self[i][method](self[i], ...);
	end
end

function Sliced:Show() self:Each("Show"); end
function Sliced:Hide() self:Each("Hide"); end
function Sliced:SetShown(shown) self:Each(shown and "Show" or "Hide"); end
function Sliced:SetAlpha(alpha) self:Each("SetAlpha", alpha); end
function Sliced:SetVertexColor(r, g, b) self:Each("SetVertexColor", r, g, b); end
function Sliced:SetBlendMode(mode) self:Each("SetBlendMode", mode); end

-- left, top, right, bottom: how far the piece sticks out of `parent` on each side.
function UI.Slices(parent, layer, name, side, cap, left, top, right, bottom)
	left, top, right, bottom = left or 0, top or 0, right or 0, bottom or 0;
	local self = setmetatable({ side = side, cap = cap }, Sliced);
	for i = 1, (cap and 9 or 3) do
		self[i] = parent:CreateTexture(nil, layer);
	end
	if ( cap ) then
		local corners = { { 1, "TOPLEFT", -left, top }, { 3, "TOPRIGHT", right, top },
			{ 7, "BOTTOMLEFT", -left, -bottom }, { 9, "BOTTOMRIGHT", right, -bottom } };
		for _, c in ipairs(corners) do
			self[c[1]]:SetWidth(side);
			self[c[1]]:SetHeight(cap);
			self[c[1]]:SetPoint(c[2], parent, c[2], c[3], c[4]);
		end
		local function Between(i, a, aPoint, b, bPoint)
			self[i]:SetPoint("TOPLEFT", self[a], aPoint);
			self[i]:SetPoint("BOTTOMRIGHT", self[b], bPoint);
		end
		Between(2, 1, "TOPRIGHT", 3, "BOTTOMLEFT");
		Between(4, 1, "BOTTOMLEFT", 7, "TOPRIGHT");
		Between(5, 1, "BOTTOMRIGHT", 9, "TOPLEFT");
		Between(6, 3, "BOTTOMLEFT", 9, "TOPRIGHT");
		Between(8, 7, "TOPRIGHT", 9, "BOTTOMLEFT");
	else
		self[1]:SetWidth(side);
		self[1]:SetPoint("TOPLEFT", parent, "TOPLEFT", -left, top);
		self[1]:SetPoint("BOTTOMLEFT", parent, "BOTTOMLEFT", -left, -bottom);
		self[3]:SetWidth(side);
		self[3]:SetPoint("TOPRIGHT", parent, "TOPRIGHT", right, top);
		self[3]:SetPoint("BOTTOMRIGHT", parent, "BOTTOMRIGHT", right, -bottom);
		self[2]:SetPoint("TOPLEFT", self[1], "TOPRIGHT");
		self[2]:SetPoint("BOTTOMRIGHT", self[3], "BOTTOMLEFT");
	end
	self:SetArt(name);
	return self;
end

function UI.SetShown(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

function UI.Text(parent, font, justify, layer)
	local text = parent:CreateFontString(nil, layer or "OVERLAY", font);
	if ( justify ) then
		text:SetJustifyH(justify);
	end
	return text;
end

function UI.Color(text, color)
	text:SetTextColor(color[1], color[2], color[3]);
end

-- A page's painted background, under the title bar.
local function Background(page, file)
	local texture = page:CreateTexture(nil, "BACKGROUND");
	texture:SetTexture(MEDIA .. file);
	texture:SetPoint("TOPLEFT", page, "TOPLEFT", 8, -22);
	texture:SetPoint("BOTTOMRIGHT", page, "BOTTOMRIGHT", -8, 8);
	return texture;
end

-- The shield with a number on it.
function UI.Shield(parent, width, height, font)
	local shield = CreateFrame("Frame", nil, parent);
	shield:SetWidth(width);
	shield:SetHeight(height);
	local icon = UI.SetArt(shield:CreateTexture(nil, "ARTWORK"), "Shield");
	icon:SetAllPoints(shield);
	local points = UI.Text(shield, font, "CENTER");
	points:SetPoint("CENTER", shield, "CENTER", 0, -height * 0.09);
	shield.Icon = icon;
	shield.Points = points;
	return shield;
end

-- The gold-framed progress bar; SetProgress takes 0 to 1.
function UI.ProgressBar(parent, height)
	local bar = CreateFrame("Frame", nil, parent);
	bar:SetHeight(height);
	local back = bar:CreateTexture(nil, "BACKGROUND");
	back:SetTexture(WHITE);
	back:SetVertexColor(0.04, 0.05, 0.07, 0.95);
	back:SetAllPoints(bar);
	local fill = UI.SetArt(bar:CreateTexture(nil, "BORDER"), "BarFill");
	fill:SetPoint("TOPLEFT", bar, "TOPLEFT");
	fill:SetPoint("BOTTOMLEFT", bar, "BOTTOMLEFT");
	UI.Slices(bar, "ARTWORK", "BarFrame", 10, 8, 5, 5, 5, 5);
	bar.Fill = fill;
	bar.Text = UI.Text(bar, "NumberFontNormal", "CENTER");
	bar.Text:SetPoint("CENTER", bar, "CENTER", 0, 0);
	function bar:SetProgress(value)
		value = math.max(0, math.min(1, value));
		self.progress = value;
		local width = self:GetWidth() * value;
		if ( width < 0.5 ) then
			self.Fill:Hide();
		else
			self.Fill:SetWidth(width);
			self.Fill:Show();
		end
	end
	return bar;
end

-- A list that scrolls: a clip, a child to put things on, a thin bar and the mouse wheel.
function UI.ScrollArea(name, parent, step)
	local area = CreateFrame("ScrollFrame", name, parent);
	local child = CreateFrame("Frame", nil, area);
	child:SetWidth(10);
	child:SetHeight(10);
	area:SetScrollChild(child);
	area.Child = child;

	local bar = CreateFrame("Slider", nil, area);
	bar:SetOrientation("VERTICAL");
	bar:SetWidth(8);
	bar:SetPoint("TOPLEFT", area, "TOPRIGHT", 5, -2);
	bar:SetPoint("BOTTOMLEFT", area, "BOTTOMRIGHT", 5, 2);
	local track = bar:CreateTexture(nil, "BACKGROUND");
	track:SetTexture(WHITE);
	track:SetVertexColor(0, 0, 0, 0.55);
	track:SetAllPoints(bar);
	bar:SetThumbTexture(WHITE);
	local thumb = bar:GetThumbTexture();
	thumb:SetVertexColor(0.72, 0.56, 0.32, 1);
	thumb:SetWidth(8);
	thumb:SetHeight(48);
	bar:SetMinMaxValues(0, 0);
	bar:SetValueStep(1);
	bar:SetValue(0);
	bar:SetScript("OnValueChanged", function(self, value)
		area:SetVerticalScroll(value);
	end);
	area.Bar = bar;

	function area:GetRange()
		return math.max(0, (self.contentHeight or 0) - self:GetHeight());
	end
	function area:SetContentHeight(height)
		self.contentHeight = height;
		self.Child:SetWidth(self:GetWidth());
		self.Child:SetHeight(math.max(1, height));
		local range = self:GetRange();
		self.Bar:SetMinMaxValues(0, range);
		self:ScrollTo(math.min(self.Bar:GetValue() or 0, range));
		UI.SetShown(self.Bar, range > 0.5);
	end
	function area:ScrollTo(offset)
		offset = math.max(0, math.min(offset, self:GetRange()));
		self.Bar:SetValue(offset);
		self:SetVerticalScroll(offset);
	end
	-- Bring the part from `top` to `bottom` (measured down the child) into view.
	function area:Reveal(top, bottom)
		local offset, height = self.Bar:GetValue() or 0, self:GetHeight();
		if ( top < offset ) then
			self:ScrollTo(top);
		elseif ( bottom > offset + height ) then
			self:ScrollTo(math.min(top, bottom - height));
		end
	end
	area:EnableMouseWheel(true);
	area:SetScript("OnMouseWheel", function(self, delta)
		self:ScrollTo((self.Bar:GetValue() or 0) - delta * step);
	end);
	return area;
end

-- The search box both lists use.
function UI.SearchBox(name, parent, width, onChange)
	local box = CreateFrame("EditBox", name, parent);
	box:SetWidth(width);
	box:SetHeight(22);
	box:SetAutoFocus(false);
	box:SetMaxLetters(40);
	box:SetFontObject(GameFontHighlightSmall);
	box:SetTextInsets(22, 20, 0, 0);
	UI.Slices(box, "BACKGROUND", "Slot", 8, 8);
	local icon = UI.Art(box, "ARTWORK", "Search", 13, 13);
	icon:SetPoint("LEFT", box, "LEFT", 6, 0);
	local hint = UI.Text(box, "GameFontDisableSmall", "LEFT", "ARTWORK");
	hint:SetPoint("LEFT", box, "LEFT", 23, 0);
	hint:SetText(SEARCH);
	local clear = CreateFrame("Button", nil, box);
	clear:SetWidth(18);
	clear:SetHeight(18);
	clear:SetPoint("RIGHT", box, "RIGHT", -2, 0);
	local cross = UI.Text(clear, "GameFontNormalSmall", "CENTER");
	cross:SetPoint("CENTER", clear, "CENTER", 0, 0);
	cross:SetText("x");
	clear:Hide();
	clear:SetScript("OnClick", function()
		box:SetText("");
		box:ClearFocus();
	end);
	local function Dress()
		local empty = box:GetText() == "";
		UI.SetShown(hint, empty);
		UI.SetShown(clear, not empty);
	end
	box:SetScript("OnTextChanged", function(self)
		Dress();
		onChange(self:GetText());
	end);
	box:SetScript("OnEscapePressed", function(self)
		if ( self:GetText() == "" ) then
			self:ClearFocus();
		else
			self:SetText("");
		end
	end);
	box:SetScript("OnEnterPressed", function(self)
		self:ClearFocus();
		if ( self.OnAccept ) then
			self:OnAccept();
		end
	end);
	return box;
end

-- Plain find, so a player's "(" or "." is only a character.
function UI.Matches(search, ...)
	if ( search == "" ) then
		return true;
	end
	for i = 1, select("#", ...) do
		local text = select(i, ...);
		if ( text and string.find(string.lower(text), search, 1, true) ) then
			return true;
		end
	end
	return false;
end

-- The description line of a spell, read off a tooltip nobody sees.
local reader = CreateFrame("GameTooltip", "CenturionLegacyTooltipReader", nil, "GameTooltipTemplate");
function UI.SpellText(spell)
	reader:SetOwner(UIParent, "ANCHOR_NONE");
	reader:ClearLines();
	reader:SetHyperlink("spell:" .. spell);
	for i = reader:NumLines() or 0, 2, -1 do
		local line = _G["CenturionLegacyTooltipReaderTextLeft" .. i];
		local text = line and line:GetText();
		if ( text and text ~= "" and text ~= " " ) then
			return text;
		end
	end
	return "";
end

function UI.Points(count)
	return count == 1 and "1 Legacy Point" or count .. " Legacy Points";
end

-- ------------------------------------------------------------------ the frame

local frame = CreateFrame("Frame", "CenturionLegacyFrame", UIParent);
frame:SetWidth(WIDTH);
frame:SetHeight(HEIGHT);
frame:SetFrameStrata("MEDIUM");
frame:SetToplevel(true);
frame:EnableMouse(true);
frame:Hide();
UIPanelWindows["CenturionLegacyFrame"] = { area = "doublewide", pushable = 0, whileDead = 1 };

do
	local base = frame:CreateTexture(nil, "BACKGROUND");
	base:SetTexture(WHITE);
	base:SetVertexColor(0.05, 0.045, 0.04, 1);
	base:SetPoint("TOPLEFT", frame, "TOPLEFT", 6, -6);
	base:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -6, 6);
end

-- Border, title and close button sit over the pages.
local chrome = CreateFrame("Frame", nil, frame);
chrome:SetAllPoints(frame);
UI.Slices(chrome, "ARTWORK", "Frame", 20, 20);
do
	local bar = chrome:CreateTexture(nil, "BACKGROUND");
	bar:SetTexture(WHITE);
	bar:SetPoint("TOPLEFT", chrome, "TOPLEFT", 8, -8);
	bar:SetPoint("TOPRIGHT", chrome, "TOPRIGHT", -8, -8);
	bar:SetHeight(19);
	bar:SetGradientAlpha("VERTICAL", 0.1, 0.07, 0.04, 1, 0.23, 0.17, 0.1, 1);
	local line = chrome:CreateTexture(nil, "BORDER");
	line:SetTexture(WHITE);
	line:SetVertexColor(0.66, 0.49, 0.26, 1);
	line:SetPoint("TOPLEFT", bar, "BOTTOMLEFT");
	line:SetPoint("TOPRIGHT", bar, "BOTTOMRIGHT");
	line:SetHeight(1);
end
local title = UI.Text(chrome, "GameFontNormal", "CENTER");
title:SetPoint("TOP", chrome, "TOP", 0, -12);
local portrait = UI.Art(chrome, "OVERLAY", "Shield", 45, 62);
portrait:SetPoint("TOPLEFT", chrome, "TOPLEFT", 2, 10);
local close = CreateFrame("Button", nil, chrome, "UIPanelCloseButton");
close:SetPoint("TOPRIGHT", chrome, "TOPRIGHT", 0, -1);
close:SetScript("OnClick", function()
	HideUIPanel(frame);
end);

-- ------------------------------------------------------------------ pages and tabs

local pages, tabs = {}, {};
UI.PAGE_TRACK, UI.PAGE_CHALLENGES, UI.PAGE_TREES = 1, 2, 3;

local TABS = {
	{ tip = "Legacy Rewards", icon = "Interface\\Icons\\UI_Chat" },
	{ tip = "Legacy Challenges", icon = "Interface\\Icons\\Achievement_GuildPerk_HonorableMention" },
	{ tip = "Legacy Trees", icon = "Interface\\Icons\\Achievement_GuildPerk_EverybodysFriend" },
};

function UI.NewPage(index, name, background)
	local page = CreateFrame("Frame", nil, frame);
	page:SetAllPoints(frame);
	page:Hide();
	page.title = name;
	Background(page, background);
	pages[index] = page;
	return page;
end

function UI.RaiseChrome()
	local top = frame:GetFrameLevel() + 40;
	chrome:SetFrameLevel(top);
	close:SetFrameLevel(top + 2);
end

function UI.SelectPage(index)
	frame.page = index;
	for i, page in pairs(pages) do
		UI.SetShown(page, i == index);
	end
	for i, tab in ipairs(tabs) do
		tab.Back:SetTexture(nil);
		UI.SetArt(tab.Back, i == index and "TabSelected" or "Tab");
		tab.Icon:SetVertexColor(i == index and 1 or 0.6, i == index and 1 or 0.6, i == index and 1 or 0.6);
	end
	title:SetText(pages[index] and pages[index].title or "");
end

for i, info in ipairs(TABS) do
	local tab = CreateFrame("Button", nil, frame);
	tab:SetWidth(48);
	tab:SetHeight(52);
	if ( i == 1 ) then
		tab:SetPoint("TOPLEFT", frame, "TOPRIGHT", -4, -60);
	else
		tab:SetPoint("TOPLEFT", tabs[i - 1], "BOTTOMLEFT", 0, -2);
	end
	tab.Back = UI.Art(tab, "BACKGROUND", "Tab", 48, 52);
	tab.Back:SetAllPoints(tab);
	tab.Icon = tab:CreateTexture(nil, "ARTWORK");
	tab.Icon:SetTexture(info.icon);
	tab.Icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
	tab.Icon:SetWidth(32);
	tab.Icon:SetHeight(32);
	tab.Icon:SetPoint("CENTER", tab, "CENTER", -3, 0);
	local light = tab:CreateTexture(nil, "HIGHLIGHT");
	light:SetTexture(WHITE);
	light:SetVertexColor(1, 0.9, 0.6, 0.18);
	light:SetAllPoints(tab.Icon);
	tab:SetScript("OnClick", function()
		PlaySound("igCharacterInfoTab");
		UI.SelectPage(i);
	end);
	tab:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
		GameTooltip:SetText(info.tip);
		GameTooltip:Show();
	end);
	tab:SetScript("OnLeave", function()
		GameTooltip:Hide();
	end);
	tabs[i] = tab;
end

frame:SetScript("OnShow", function()
	PlaySound("igCharacterInfoOpen");
	UI.RaiseChrome();
	UI.SelectPage(frame.page or (Legacy.HasTournamentPoints() and UI.PAGE_TREES or UI.PAGE_TRACK));
	UpdateMicroButtons();
end);
frame:SetScript("OnHide", function()
	PlaySound("igCharacterInfoClose");
	UpdateMicroButtons();
end);

function CenturionLegacy_Toggle()
	if ( frame:IsShown() ) then
		HideUIPanel(frame);
	elseif ( Legacy.IsUnlocked() ) then
		ShowUIPanel(frame);
	end
end

-- Open the window on one page.
function UI.Open(index)
	if ( not Legacy.IsUnlocked() ) then
		return false;
	end
	ShowUIPanel(frame);
	UI.SelectPage(index);
	return true;
end

-- ------------------------------------------------------------------ the reward track

local BAR_WIDTH = 850;
local CARD_WIDTH, CARD_HEIGHT, CARD_SPACING = 216, 241, -5;
local CARDS_SHOWN = 4;

local track = UI.NewPage(UI.PAGE_TRACK, "Progress Track", "BgTrack");
UI.Track = track;
track.first = 1;

local bigShield = UI.Shield(track, 92, 128, "GameFontNormalHuge");
bigShield:SetPoint("TOP", track, "TOP", 0, -42);
UI.Color(bigShield.Points, UI.TEXT);
local pointsLabel = UI.Text(track, "GameFontNormalLarge", "CENTER");
pointsLabel:SetPoint("TOP", bigShield, "BOTTOM", 0, 0);
pointsLabel:SetText("Legacy Points");

local progress = UI.ProgressBar(track, 12);
progress:SetWidth(BAR_WIDTH);
progress:SetPoint("TOP", pointsLabel, "BOTTOM", 0, -55);

local shelf = CreateFrame("Frame", nil, track);
shelf:SetWidth(BAR_WIDTH);
shelf:SetHeight(CARD_HEIGHT);
shelf:SetPoint("TOP", progress, "BOTTOM", 0, -6);

local noRewards = UI.Text(track, "GameFontHighlight", "CENTER");
noRewards:SetPoint("TOP", progress, "BOTTOM", 0, -60);
noRewards:SetText("This realm has no track rewards yet.");
noRewards:Hide();

-- The name, the icon and the tooltip link of a reward. Item names come from the server, so the
-- first look can be too early: the page draws again until they are there.
function UI.DescribeReward(reward)
	if ( reward.kind == Legacy.REWARD_ITEM or reward.kind == Legacy.REWARD_QUEST ) then
		local name = GetItemInfo(reward.param1);
		return name, GetItemIcon(reward.param1), "item:" .. reward.param1;
	elseif ( reward.kind == Legacy.REWARD_TITLE ) then
		local name = GetTitleName and GetTitleName(reward.param1);
		return name and strtrim(name) or "Title", "Interface\\Icons\\INV_Scroll_11";
	elseif ( reward.kind == Legacy.REWARD_SPELL ) then
		local name, _, icon = GetSpellInfo(reward.param1);
		return name or "Spell", icon, "spell:" .. reward.param1;
	elseif ( reward.kind == Legacy.REWARD_GOLD ) then
		return GetCoinTextureString(reward.param1), "Interface\\Icons\\INV_Misc_Coin_01";
	elseif ( reward.kind == Legacy.REWARD_HONOR ) then
		return reward.param1 .. " Honor", "Interface\\Icons\\INV_BannerPVP_02";
	end
	return "Reward", "Interface\\Icons\\INV_Misc_Gift_01";
end

local function CanClaim(reward)
	return reward.kind ~= Legacy.REWARD_QUEST and reward.level <= (Legacy.GetTrack()) and not Legacy.IsClaimed(reward.id);
end

local function CardTooltip(card)
	local reward = card.reward;
	local name, _, link = UI.DescribeReward(reward);
	GameTooltip:SetOwner(card, "ANCHOR_RIGHT", -8, -8);
	if ( link ) then
		GameTooltip:SetHyperlink(link);
	else
		GameTooltip:SetText(name or "", 1, 1, 1);
	end
	GameTooltip:AddLine(" ");
	local level = Legacy.GetTrack();
	if ( Legacy.IsClaimed(reward.id) ) then
		GameTooltip:AddLine("You have this reward.", 0.45, 1, 0.45, true);
	elseif ( level < reward.level ) then
		GameTooltip:AddLine("Reached at " .. UI.Points(reward.level) .. ".", 1, 0.82, 0, true);
		if ( reward.kind == Legacy.REWARD_QUEST ) then
			GameTooltip:AddLine("Innkeeper Wiley in Ratchet will have it for you then.", 0.8, 0.8, 0.8, true);
		end
	elseif ( reward.kind == Legacy.REWARD_QUEST ) then
		GameTooltip:AddLine("Waiting for you: see Innkeeper Wiley in Ratchet.", 0.45, 1, 0.45, true);
	else
		GameTooltip:AddLine("Click to claim.", 0.45, 1, 0.45, true);
	end
	GameTooltip:Show();
end

local cards = {};
local function NewCard(i)
	local card = CreateFrame("Button", nil, shelf);
	card:SetWidth(CARD_WIDTH);
	card:SetHeight(CARD_HEIGHT);
	card:SetPoint("TOPLEFT", shelf, "TOPLEFT", (i - 1) * (CARD_WIDTH + CARD_SPACING), 0);
	card.Back = UI.Slices(card, "BACKGROUND", "CardOff", 12, 12, -8, -8, -8, -4);
	card.Light = UI.Slices(card, "BORDER", "Selected", 14, 14, -5, -5, -5, -1);
	card.Light:Hide();
	card.Icon = card:CreateTexture(nil, "ARTWORK");
	card.Icon:SetWidth(64);
	card.Icon:SetHeight(64);
	card.Icon:SetPoint("TOP", card, "TOP", 0, -60);
	card.Edge = UI.Art(card, "OVERLAY", "IconGrey", 82, 82);
	card.Edge:SetPoint("CENTER", card.Icon, "CENTER");
	card.Square = UI.Art(card, "OVERLAY", "DiamondOff", 52, 52);
	card.Square:SetPoint("CENTER", card, "TOP", 0, -8);
	card.Check = UI.Art(card, "OVERLAY", "Check", 26, 26);
	card.Check:SetPoint("TOPRIGHT", card, "TOPRIGHT", -20, -17);
	-- text on a frame of its own, over the diamond whatever order the client draws the layer in
	local over = CreateFrame("Frame", nil, card);
	over:SetAllPoints(card);
	card.Level = UI.Text(over, "GameFontNormal", "CENTER");
	card.Level:SetPoint("CENTER", card.Square, "CENTER", 0, 0);
	card.Name = UI.Text(over, "GameFontHighlightMedium", "CENTER");
	card.Name:SetWidth(168);
	card.Name:SetPoint("TOP", card.Edge, "BOTTOM", 0, -4);
	card.Note = UI.Text(over, "GameFontNormalSmall", "CENTER");
	card.Note:SetWidth(176);
	card.Note:SetPoint("BOTTOM", card, "BOTTOM", 0, 18);
	card:SetScript("OnEnter", function(self)
		self.Light:Show();
		CardTooltip(self);
	end);
	card:SetScript("OnLeave", function(self)
		self.Light:Hide();
		GameTooltip:Hide();
	end);
	card:SetScript("OnClick", function(self)
		if ( IsModifiedClick("CHATLINK") and ChatEdit_GetActiveWindow and ChatEdit_GetActiveWindow() ) then
			local _, _, link = UI.DescribeReward(self.reward);
			local itemLink = link and string.find(link, "^item") and select(2, GetItemInfo(self.reward.param1));
			if ( itemLink ) then
				ChatEdit_InsertLink(itemLink);
			end
		elseif ( CanClaim(self.reward) ) then
			PlaySound("igMainMenuOptionCheckBoxOn");
			Legacy.Claim(self.reward.id);
		end
	end);
	cards[i] = card;
	return card;
end

local function PageButton(point, x, art, step)
	local button = CreateFrame("Button", nil, track);
	button:SetWidth(32);
	button:SetHeight(32);
	button:SetPoint(point, progress, point, x, 34);
	button:SetNormalTexture("Interface\\Buttons\\UI-SpellbookIcon-" .. art .. "Page-Up");
	button:SetPushedTexture("Interface\\Buttons\\UI-SpellbookIcon-" .. art .. "Page-Down");
	button:SetDisabledTexture("Interface\\Buttons\\UI-SpellbookIcon-" .. art .. "Page-Disabled");
	button:SetHighlightTexture("Interface\\Buttons\\UI-Common-MouseHilight");
	button:SetScript("OnClick", function()
		PlaySound("igCharacterInfoTab");
		track.first = track.first + step;
		track:Refresh();
	end);
	return button;
end
local previous = PageButton("LEFT", 0, "Prev", -1);
local following = PageButton("RIGHT", 0, "Next", 1);

-- How far along the bar a track level lies, with the card of rewards[first] in the first place.
-- Between two cards the bar runs evenly from one level to the next; past the last card it stops.
function UI.TrackPosition(rewards, first, level)
	local lastLevel, lastX = 0, 0;
	for i, reward in ipairs(rewards) do
		local x = (i - first) * (CARD_WIDTH + CARD_SPACING) + CARD_WIDTH / 2;
		if ( level < reward.level ) then
			lastX = lastX + (x - lastX) * (level - lastLevel) / math.max(1, reward.level - lastLevel);
			break;
		end
		lastLevel, lastX = reward.level, x;
	end
	return math.max(0, math.min(1, lastX / BAR_WIDTH));
end

function track:Refresh()
	local level = Legacy.GetTrack();
	local rewards = Legacy.GetRewards();
	bigShield.Points:SetText(Legacy.GetEarned());

	local last = math.max(1, #rewards - CARDS_SHOWN + 1);
	self.first = math.max(1, math.min(self.first, last));
	UI.SetShown(previous, last > 1);
	UI.SetShown(following, last > 1);
	if ( self.first > 1 ) then previous:Enable(); else previous:Disable(); end
	if ( self.first < last ) then following:Enable(); else following:Disable(); end
	UI.SetShown(noRewards, #rewards == 0);

	self.waiting = nil;
	for i = 1, CARDS_SHOWN do
		local reward = rewards[self.first + i - 1];
		local card = cards[i] or NewCard(i);
		card.reward = reward;
		if ( reward ) then
			local reached = reward.level <= level;
			local name, icon, link = UI.DescribeReward(reward);
			if ( not name ) then
				-- asks the server for the item
				if ( link ) then
					reader:SetOwner(UIParent, "ANCHOR_NONE");
					reader:SetHyperlink(link);
				end
				self.waiting = 0.5;
			end
			card.Back:SetArt(reward.level == level and "CardNow" or reached and "CardOn" or "CardOff");
			UI.SetArt(card.Edge, reached and "IconGold" or "IconGrey");
			UI.SetArt(card.Square, reached and "Diamond" or "DiamondOff");
			card.Icon:SetTexture(icon);
			card.Icon:SetTexCoord(0.06, 0.94, 0.06, 0.94);
			card.Icon:SetDesaturated(not reached);
			card.Level:SetText(reward.level);
			UI.Color(card.Level, reached and UI.TEXT or UI.DIM);
			card.Name:SetText(name or "...");
			UI.Color(card.Name, reached and UI.TEXT or UI.DIM);
			UI.SetShown(card.Check, reached);
			local claimed = Legacy.IsClaimed(reward.id);
			if ( not reached ) then
				card.Note:SetText("");
			elseif ( claimed ) then
				card.Note:SetText("Collected");
				UI.Color(card.Note, UI.GREEN);
			else
				card.Note:SetText(reward.kind == Legacy.REWARD_QUEST and "Waiting in Ratchet" or "Click to claim");
				UI.Color(card.Note, UI.GOLD);
			end
			card:Show();
		else
			card:Hide();
		end
	end
	progress:SetProgress(UI.TrackPosition(rewards, self.first, level));
	UI.SetShown(progress, #rewards > 0);
end

track:SetScript("OnShow", function(self)
	self.first = 1;
	self:Refresh();
end);
track:SetScript("OnUpdate", function(self, elapsed)
	if ( self.waiting ) then
		self.waiting = self.waiting - elapsed;
		if ( self.waiting <= 0 ) then
			self:Refresh();
		end
	end
end);

-- ------------------------------------------------------------------ answers from the server

local REFUSALS = {
	[1] = "The Legacy system is not available to this character.",
	[2] = "The realm did not understand that change.",
	[4] = "Spend more points in this tree first.",
	[5] = "A perk that leads there is not at full rank.",
	[6] = "That perk cannot be learned yet.",
	[7] = "You have spent talent points that come from Talented. Reset your talents first.",
	[8] = "You can't do that in combat.",
	[9] = "That reward is not available.",
	[10] = "Make room in your bags first.",
	[11] = "Innkeeper Wiley in Ratchet hands that reward out.",
};

function UI.RefusalText(code)
	if ( code == 3 ) then
		return "You can spend " .. Legacy.GetCap() .. " Legacy Points at most, and no more than your account has earned.";
	end
	return REFUSALS[code] or "That did not work (" .. tostring(code) .. ").";
end

Legacy.Listen(function(event, what, code)
	if ( event == "OFF" or (event == "STATE" and not Legacy.IsUnlocked()) ) then
		if ( frame:IsShown() ) then
			HideUIPanel(frame);
		end
	elseif ( event == "RESULT" ) then
		if ( code ~= 0 ) then
			UIErrorsFrame:AddMessage(UI.RefusalText(code), 1, 0.1, 0.1, 1);
		elseif ( what == "SET" ) then
			PlaySound("igQuestListComplete");
		end
	elseif ( (event == "STATE" or event == "DEFS") and track:IsVisible() ) then
		track:Refresh();
	end
end);
