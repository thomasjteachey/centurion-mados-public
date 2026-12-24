-- CenturionLegacyChallenges.lua - the Legacy window's second page: the challenges.
--
-- Challenges are achievements that bring Legacy Points. The categories stand on the left with a
-- search box and a filter over them, the chosen category's challenges on the right, one card each;
-- a click opens a card to show how far along it is.

local Legacy = CenturionLegacy;
local UI = CenturionLegacyUI;

local CLASS_CATEGORIES = { DRUID = 15577, HUNTER = 15578, MAGE = 15579, PALADIN = 15580, PRIEST = 15581,
	ROGUE = 15582, SHAMAN = 15583, WARLOCK = 15584, WARRIOR = 15585 };

local ROW_HEIGHT, ROW_SPACING, INDENT = 25, 1, 10;
local CARD_WIDTH, CARD_HEIGHT, CARD_SPACING = 516, 122, 5;
local TEXT_X, TEXT_X_WITH_SIGN, TEXT_WIDTH, TEXT_LINES_HEIGHT = 86, 110, 330, 26;
local OBJECTIVE_HEIGHT = 30;
local FILL_TIME = 0.5;

local page = UI.NewPage(UI.PAGE_CHALLENGES, "Legacy Challenges", "BgChallenges");
UI.Challenges = page;

local search = "";
local filter = { earned = true, incomplete = true };
local collapsed = {};       -- parent category -> true
local selectedCard;         -- the challenge whose card is open

do
	local divider = page:CreateTexture(nil, "BORDER");
	divider:SetTexture(UI.WHITE);
	divider:SetVertexColor(0.66, 0.49, 0.26, 0.8);
	divider:SetWidth(2);
	divider:SetPoint("TOPLEFT", page, "TOPLEFT", 328, -80);
	divider:SetPoint("BOTTOMLEFT", page, "BOTTOMLEFT", 328, 9);
end

-- ------------------------------------------------------------------ what the filters let through

local function IsVisible(challenge)
	if ( challenge.mine and not filter.earned or not challenge.mine and not filter.incomplete ) then
		return false;
	end
	return UI.Matches(search, challenge.name, challenge.description);
end

-- The categories with something to show, in order: { category, depth, parent, ids }.
function page.GetRows()
	local rows = {};
	local function Add(category, depth)
		local ids = {};
		for _, id in ipairs(category.challenges) do
			if ( IsVisible(Legacy.GetChallenge(id)) ) then
				ids[#ids + 1] = id;
			end
		end
		local at = #rows + 1;
		rows[at] = { category = category, depth = depth, parent = #category.children > 0, ids = ids };
		for _, child in ipairs(category.children) do
			Add(child, depth + 1);
		end
		if ( #rows == at and #ids == 0 ) then
			table.remove(rows);
		end
	end
	for _, category in ipairs(Legacy.GetCategories()) do
		Add(category, 0);
	end
	return rows;
end

local function FiltersAreDefault()
	return filter.earned and filter.incomplete;
end

-- ------------------------------------------------------------------ summary over the cards

local summary = UI.ProgressBar(page, 18);
summary:SetWidth(520);
summary:SetPoint("TOPLEFT", page, "TOPLEFT", 310, -48);
local summaryShield = UI.Shield(summary, 32, 44, "GameFontNormal");
summaryShield:SetPoint("CENTER", summary, "LEFT", -2, 0);
summary:SetScript("OnUpdate", function(self, elapsed)
	if ( self.time ) then
		self.time = math.min(FILL_TIME, self.time + elapsed);
		self:SetProgress(self.target * self.time / FILL_TIME);
		if ( self.time >= FILL_TIME ) then
			self.time = nil;
		end
	end
end);

local function RefreshSummary(animate)
	local earned, total = Legacy.GetEarned(), Legacy.GetTotalPoints();
	summary.Text:SetText(string.format("Legacy Points %d / %d", earned, total));
	summary.target = total > 0 and earned / total or 0;
	if ( animate ) then
		summary.time = 0;
		summary:SetProgress(0);
	elseif ( not summary.time ) then
		summary:SetProgress(summary.target);
	end
end

-- ------------------------------------------------------------------ category list

local box = UI.SearchBox("CenturionLegacyChallengeSearch", page, 186, function(text)
	search = string.lower(strtrim(text));
	page:Refresh();
end);
box:SetPoint("TOPLEFT", page, "TOPLEFT", 14, -56);
page.SearchBox = box;

local filterMenu = CreateFrame("Frame", "CenturionLegacyFilterMenu", page, "UIDropDownMenuTemplate");
filterMenu:Hide();
local function SetFilter(key, value)
	filter[key] = value;
	page:Refresh();
end
page.SetFilter = SetFilter;
local function ResetFilters()
	filter.earned, filter.incomplete = true, true;
	page:Refresh();
end
page.ResetFilters = ResetFilters;
UIDropDownMenu_Initialize(filterMenu, function()
	for _, entry in ipairs({ { "earned", ACHIEVEMENTFRAME_FILTER_COMPLETED }, { "incomplete", ACHIEVEMENTFRAME_FILTER_INCOMPLETE } }) do
		local info = UIDropDownMenu_CreateInfo();
		info.text = entry[2];
		info.checked = filter[entry[1]];
		info.keepShownOnClick = 1;
		info.func = function()
			SetFilter(entry[1], not filter[entry[1]]);
		end;
		UIDropDownMenu_AddButton(info);
	end
	local info = UIDropDownMenu_CreateInfo();
	info.text = RESET;
	info.notCheckable = 1;
	info.disabled = FiltersAreDefault();
	info.func = ResetFilters;
	UIDropDownMenu_AddButton(info);
end, "MENU");
local filterButton = CreateFrame("Button", "CenturionLegacyFilterButton", page, "UIPanelButtonTemplate");
filterButton:SetWidth(74);
filterButton:SetHeight(22);
filterButton:SetPoint("LEFT", box, "RIGHT", 6, 0);
filterButton:SetText(FILTER);
filterButton:SetScript("OnClick", function(self)
	PlaySound("igMainMenuOptionCheckBoxOn");
	ToggleDropDownMenu(1, nil, filterMenu, self, 0, 0);
end);

local list = UI.ScrollArea("CenturionLegacyCategoryScroll", page, ROW_HEIGHT * 2);
list:SetWidth(298);
list:SetHeight(480);
list:SetPoint("TOPLEFT", page, "TOPLEFT", 10, -84);

local rowButtons = {};
local function RowButton(i)
	local button = rowButtons[i];
	if ( button ) then
		return button;
	end
	button = CreateFrame("Button", nil, list.Child);
	button:SetHeight(ROW_HEIGHT);
	button.Back = UI.Slices(button, "BACKGROUND", "Row", 10, 10);
	button.Text = UI.Text(button, "GameFontNormal", "LEFT");
	button.Text:SetPoint("LEFT", button, "LEFT", 12, 0);
	button.Sign = UI.Art(button, "ARTWORK", "Plus", 16, 16);
	button.Sign:SetPoint("RIGHT", button, "RIGHT", -8, 0);
	button.Notice = UI.Art(button, "OVERLAY", "Notice", 14, 14);
	local light = button:CreateTexture(nil, "HIGHLIGHT");
	light:SetTexture(UI.WHITE);
	light:SetVertexColor(1, 0.85, 0.5, 0.12);
	light:SetPoint("TOPLEFT", button, "TOPLEFT", 2, -2);
	light:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -2, 2);
	button:SetScript("OnClick", function(self)
		PlaySound("igMainMenuOptionCheckBoxOn");
		page:ClickCategory(self.row);
	end);
	rowButtons[i] = button;
	return button;
end

function page:ClickCategory(row)
	local category = row.category.id;
	if ( row.parent ) then
		collapsed[category] = not collapsed[category] or nil;
	end
	if ( #row.ids > 0 or not row.parent ) then
		self:SelectCategory(category);
	else
		Legacy.MarkCategoryViewed(category);
		self:Refresh();
	end
end

function page:SelectCategory(category)
	if ( self.category ~= category ) then
		self.category = category;
		selectedCard = nil;
		self.toTop = true;
	end
	Legacy.MarkCategoryViewed(category);
	self:Refresh();
end

local function RefreshRows(rows)
	local shown, y, hiddenBelow = 0, 0, nil;
	local selectedTop;
	for _, row in ipairs(rows) do
		if ( hiddenBelow and row.depth <= hiddenBelow ) then
			hiddenBelow = nil;
		end
		if ( not hiddenBelow ) then
			shown = shown + 1;
			local id = row.category.id;
			local button = RowButton(shown);
			local selected = id == page.category;
			button.row = row;
			button:ClearAllPoints();
			button:SetPoint("TOPLEFT", list.Child, "TOPLEFT", row.depth * INDENT, -y);
			button:SetWidth(296 - row.depth * INDENT);
			button.Back:SetArt(row.parent and "RowHeader" or selected and "RowSelected" or "Row");
			button.Text:SetText(row.category.name);
			UI.Color(button.Text, selected and UI.TEXT or UI.GOLD);
			UI.SetShown(button.Sign, row.parent);
			UI.SetArt(button.Sign, collapsed[id] and "Plus" or "Minus");
			button.Notice:ClearAllPoints();
			button.Notice:SetPoint("RIGHT", button, "RIGHT", row.parent and -30 or -10, 0);
			UI.SetShown(button.Notice, Legacy.IsCategoryUnviewed(id));
			button:Show();
			if ( selected ) then
				selectedTop = y;
			end
			y = y + ROW_HEIGHT + ROW_SPACING;
			if ( row.parent and collapsed[id] ) then
				hiddenBelow = row.depth;
			end
		end
	end
	for i = shown + 1, #rowButtons do
		rowButtons[i]:Hide();
	end
	list:SetContentHeight(y);
	return selectedTop;
end

-- ------------------------------------------------------------------ the cards

local pane = UI.ScrollArea("CenturionLegacyChallengeScroll", page, 60);
pane:SetWidth(CARD_WIDTH);
pane:SetHeight(480);
pane:SetPoint("TOPLEFT", page, "TOPLEFT", 352, -84);

local empty = UI.Text(page, "GameFontHighlight", "CENTER");
empty:SetPoint("CENTER", pane, "CENTER", 0, 60);
empty:SetWidth(360);
empty:SetText("No challenge fits this search and filter.");
empty:Hide();

-- The cards fade out where the list goes on.
local fades = CreateFrame("Frame", nil, page);
fades:SetAllPoints(pane);
local function Fade(point, from, to)
	local fade = fades:CreateTexture(nil, "OVERLAY");
	fade:SetTexture(UI.WHITE);
	fade:SetPoint(point .. "LEFT", fades, point .. "LEFT");
	fade:SetPoint(point .. "RIGHT", fades, point .. "RIGHT");
	fade:SetHeight(22);
	fade:SetGradientAlpha("VERTICAL", 0.05, 0.045, 0.04, from, 0.05, 0.045, 0.04, to);
	fade:Hide();
	return fade;
end
local fadeTop, fadeBottom = Fade("TOP", 0, 0.9), Fade("BOTTOM", 0.9, 0);
pane.Bar:HookScript("OnValueChanged", function(self, value)
	UI.SetShown(fadeTop, value > 1);
	UI.SetShown(fadeBottom, value < pane:GetRange() - 1);
end);

local function IsTracked(id)
	for i = 1, select("#", GetTrackedAchievements()) do
		if ( select(i, GetTrackedAchievements()) == id ) then
			return true;
		end
	end
	return false;
end

function page.ToggleTracking(id)
	if ( IsTracked(id) ) then
		RemoveTrackedAchievement(id);
	elseif ( GetNumTrackedAchievements() >= WATCHFRAME_MAXACHIEVEMENTS ) then
		UIErrorsFrame:AddMessage(string.format(ACHIEVEMENT_WATCH_TOO_MANY, WATCHFRAME_MAXACHIEVEMENTS), 1, 0.1, 0.1, 1);
	elseif ( Legacy.GetChallenge(id).mine ) then
		UIErrorsFrame:AddMessage(ERR_ACHIEVEMENT_WATCH_COMPLETED, 1, 0.1, 0.1, 1);
	else
		AddTrackedAchievement(id);
	end
	WatchFrame_Update();
	page:Refresh();
end

local measure = UI.Text(page, "GameFontHighlightSmall", "LEFT");
measure:SetPoint("TOPLEFT", page, "TOPLEFT", 0, 0);
measure:SetWidth(TEXT_WIDTH);
measure:SetAlpha(0);
local function TextHeight(text)
	measure:SetText(text);
	return math.max(TEXT_LINES_HEIGHT, measure:GetHeight());
end

-- What the open card lists: { text, done, quantity, needed } per criterion; quantity only for
-- those that count.
function page.GetObjectives(id, done)
	local objectives = {};
	for i = 1, GetAchievementNumCriteria(id) or 0 do
		local text, _, completed, quantity, needed, _, flags = GetAchievementCriteriaInfo(id, i);
		local counts = (needed or 0) > 1 or bit.band(flags or 0, 1) == 1;
		objectives[i] = { text = text or "", done = done or completed, quantity = counts and
			(done and needed or math.min(quantity or 0, needed)) or nil, needed = needed };
	end
	return objectives;
end

local cards = {};
local function Objective(card, i)
	local row = card.Objectives[i];
	if ( row ) then
		return row;
	end
	row = CreateFrame("Frame", nil, card);
	row:SetHeight(OBJECTIVE_HEIGHT);
	row.Bar = UI.ProgressBar(row, 14);
	row.Bar:SetPoint("LEFT", row, "LEFT", 8, 0);
	row.Bar:SetPoint("RIGHT", row, "RIGHT", -8, 0);
	row.Text = UI.Text(row, "GameFontHighlightSmall", "LEFT");
	row.Text:SetPoint("LEFT", row, "LEFT", 28, 0);
	row.Text:SetPoint("RIGHT", row, "RIGHT", -4, 0);
	row.Check = UI.Art(row, "ARTWORK", "Check", 18, 18);
	row.Check:SetPoint("LEFT", row, "LEFT", 4, 0);
	card.Objectives[i] = row;
	return row;
end

local function CardClick(card, mouse)
	local id = card.id;
	if ( IsModifiedClick("CHATLINK") and ChatEdit_GetActiveWindow and ChatEdit_GetActiveWindow() ) then
		ChatEdit_InsertLink(GetAchievementLink(id));
	elseif ( IsModifiedClick("QUESTWATCHTOGGLE") ) then
		page.ToggleTracking(id);
	elseif ( mouse == "LeftButton" ) then
		PlaySound("igMainMenuOptionCheckBoxOn");
		selectedCard = selectedCard ~= id and id or nil;
		page.reveal = selectedCard;
		page:Refresh();
	end
end

local function CardEnter(card)
	card.hover = true;
	card.Light:Show();
	UI.SetShown(card.Track, not card.mine);
end

local function CardLeave(card)
	-- the check box is a frame of its own: moving onto it is not leaving the card
	if ( card:IsMouseOver() ) then
		return;
	end
	card.hover = nil;
	UI.SetShown(card.Light, selectedCard == card.id);
	UI.SetShown(card.Track, card.tracked);
end

local function NewCard(i)
	local card = CreateFrame("Button", nil, pane.Child);
	card:SetWidth(CARD_WIDTH);
	card:RegisterForClicks("LeftButtonUp", "RightButtonUp");
	card.Objectives = {};
	card.Back = UI.Slices(card, "BACKGROUND", "CardOff", 12, 12);
	card.Light = UI.Slices(card, "BORDER", "Selected", 14, 14, 1, 1, 1, 1);
	card.Light:Hide();
	card.Ribbon = UI.Slices(card, "BORDER", "RibbonOff", 26, nil, -76, -9, -92, 0);
	for n = 1, 3 do
		-- a strip as high as the title, not as high as the card
		local piece = card.Ribbon[n];
		piece:ClearAllPoints();
		piece:SetHeight(32);
	end
	card.Ribbon[1]:SetPoint("TOPLEFT", card, "TOPLEFT", 76, -8);
	card.Ribbon[3]:SetPoint("TOPRIGHT", card, "TOPRIGHT", -92, -8);
	card.Ribbon[2]:SetPoint("TOPLEFT", card.Ribbon[1], "TOPRIGHT");
	card.Ribbon[2]:SetPoint("TOPRIGHT", card.Ribbon[3], "TOPLEFT");
	card.Name = UI.Text(card, "GameFontNormal", "CENTER");
	card.Name:SetPoint("LEFT", card.Ribbon[1], "LEFT", 24, 1);
	card.Name:SetPoint("RIGHT", card.Ribbon[3], "RIGHT", -24, 1);
	card.Name:SetHeight(14);
	card.Icon = card:CreateTexture(nil, "ARTWORK");
	card.Icon:SetWidth(46);
	card.Icon:SetHeight(46);
	card.Icon:SetPoint("TOPLEFT", card, "TOPLEFT", 19, -25);
	card.Icon:SetTexCoord(0.06, 0.94, 0.06, 0.94);
	card.Edge = UI.Art(card, "OVERLAY", "IconGrey", 60, 60);
	card.Edge:SetPoint("CENTER", card.Icon, "CENTER");
	card.Sign = UI.Art(card, "ARTWORK", "Plus", 16, 16);
	card.Sign:SetPoint("TOPLEFT", card, "TOPLEFT", TEXT_X, -49);
	card.Text = UI.Text(card, "GameFontHighlightSmall", "LEFT");
	card.Text:SetJustifyV("TOP");
	card.Text:SetWidth(TEXT_WIDTH);
	card.Shield = UI.Shield(card, 46, 64, "GameFontNormalLarge");
	card.Shield:SetPoint("TOPRIGHT", card, "TOPRIGHT", -20, -28);
	UI.Color(card.Shield.Points, UI.TEXT);
	card.Note = UI.Text(card, "GameFontNormalSmall", "RIGHT");
	card.Note:SetPoint("TOPRIGHT", card, "TOPRIGHT", -14, -100);
	card.Check = UI.Art(card, "OVERLAY", "Check", 16, 16);
	card.Check:SetPoint("RIGHT", card.Note, "LEFT", -3, 0);
	card.Track = CreateFrame("CheckButton", "CenturionLegacyTrack" .. i, card, "UICheckButtonTemplate");
	card.Track:SetWidth(22);
	card.Track:SetHeight(22);
	card.Track:SetPoint("TOPRIGHT", card, "TOPRIGHT", -8, -6);
	card.Track:Hide();
	local label = _G["CenturionLegacyTrack" .. i .. "Text"];
	label:ClearAllPoints();
	label:SetPoint("RIGHT", card.Track, "LEFT", 0, 1);
	label:SetText(TRACK_ACHIEVEMENT);
	label:SetFontObject(GameFontNormalSmall);
	card.Track:SetScript("OnClick", function()
		page.ToggleTracking(card.id);
	end);
	card.Track:SetScript("OnLeave", function()
		CardLeave(card);
	end);
	card:SetScript("OnClick", CardClick);
	card:SetScript("OnEnter", CardEnter);
	card:SetScript("OnLeave", CardLeave);
	cards[i] = card;
	return card;
end

-- Fills a card and returns its height.
local function FillCard(card, id)
	local challenge = Legacy.GetChallenge(id);
	local open = selectedCard == id;
	local lit = challenge.mine or open;
	local objectives = page.GetObjectives(id, challenge.mine);
	local textHeight = TextHeight(challenge.description);
	local opens = #objectives > 0 or textHeight > TEXT_LINES_HEIGHT + 1;

	card.id = id;
	card.mine = challenge.mine;
	card.tracked = not challenge.mine and IsTracked(id);
	card.Back:SetArt(challenge.mine and "CardOn" or "CardOff");
	card.Ribbon:SetArt(not challenge.mine and "RibbonOff" or challenge.hardcore and "RibbonHardcore" or "RibbonNormal");
	card.Name:SetText(challenge.name);
	card.Icon:SetTexture(challenge.icon);
	card.Icon:SetDesaturated(not lit);
	UI.SetArt(card.Edge, challenge.mine and "IconGold" or "IconGrey");
	UI.SetShown(card.Sign, opens);
	UI.SetArt(card.Sign, open and "Minus" or "Plus");
	card.Text:ClearAllPoints();
	card.Text:SetPoint("TOPLEFT", card, "TOPLEFT", opens and TEXT_X_WITH_SIGN or TEXT_X, -50);
	card.Text:SetHeight(open and textHeight or TEXT_LINES_HEIGHT);
	card.Text:SetText(challenge.description);
	UI.Color(card.Name, lit and UI.TEXT or UI.DIM);
	UI.Color(card.Text, lit and UI.TEXT or UI.DIM);
	UI.SetShown(card.Shield, challenge.points > 0);
	card.Shield.Points:SetText(challenge.points);
	card.Shield.Icon:SetDesaturated(not challenge.mine);

	UI.SetShown(card.Check, challenge.mine);
	if ( challenge.mine and challenge.date > 0 ) then
		card.Note:SetText(date("%x", challenge.date));
		UI.Color(card.Note, UI.GOLD);
	elseif ( challenge.earner ) then
		card.Note:SetText("Earned by " .. challenge.earner);
		UI.Color(card.Note, UI.GOLD);
	else
		card.Note:SetText("");
	end

	card.Track:SetChecked(card.tracked);
	UI.SetShown(card.Track, card.tracked or (card.hover and not card.mine));
	UI.SetShown(card.Light, open or card.hover);

	local height = CARD_HEIGHT;
	local rows = 0;
	if ( open ) then
		height = height + textHeight - TEXT_LINES_HEIGHT;
		rows = math.ceil(#objectives / 2);
		if ( rows > 0 ) then
			height = height + rows * OBJECTIVE_HEIGHT + 8;
		end
	end
	for i = 1, math.max(open and #objectives or 0, #card.Objectives) do
		local row = Objective(card, i);
		local objective = open and objectives[i];
		if ( objective ) then
			local alone = #objectives == 1 and objective.quantity;
			local top = -(CARD_HEIGHT + textHeight - TEXT_LINES_HEIGHT) - math.floor((i - 1) / 2) * OBJECTIVE_HEIGHT;
			row:ClearAllPoints();
			row:SetPoint("TOPLEFT", card, "TOPLEFT", 14 + ((i - 1) % 2) * (CARD_WIDTH / 2 - 7), top);
			row:SetWidth(alone and CARD_WIDTH - 28 or CARD_WIDTH / 2 - 21);
			UI.SetShown(row.Bar, objective.quantity);
			UI.SetShown(row.Text, not objective.quantity);
			UI.SetShown(row.Check, not objective.quantity and objective.done);
			if ( objective.quantity ) then
				-- the bar hangs between the row's sides, so its width is not known before it is drawn
				row.Bar:SetWidth(row:GetWidth() - 16);
				row.Bar:SetProgress(objective.quantity / math.max(1, objective.needed));
				row.Bar.Text:SetText(objective.quantity .. " / " .. objective.needed);
			else
				row.Text:SetText(objective.text);
				UI.Color(row.Text, objective.done and UI.GREEN or UI.DIM);
			end
			row:Show();
		else
			row:Hide();
		end
	end
	card:SetHeight(height);
	return height;
end

local function RefreshCards(ids)
	local y = 0;
	local revealTop, revealBottom;
	for i = 1, math.max(#ids, #cards) do
		local card = cards[i] or NewCard(i);
		local id = ids[i];
		if ( id ) then
			card.hover = card.id == id and card.hover or nil;
			local height = FillCard(card, id);
			card:ClearAllPoints();
			card:SetPoint("TOPLEFT", pane.Child, "TOPLEFT", 0, -y);
			card:Show();
			if ( page.reveal == id ) then
				revealTop, revealBottom = y, y + height;
			end
			y = y + height + CARD_SPACING;
		else
			card.hover = nil;
			card:Hide();
		end
	end
	pane:SetContentHeight(math.max(0, y - CARD_SPACING));
	if ( page.toTop ) then
		pane:ScrollTo(0);
	end
	if ( revealTop ) then
		pane:Reveal(revealTop, revealBottom);
	end
	page.toTop, page.reveal = nil, nil;
	local offset = pane.Bar:GetValue() or 0;
	UI.SetShown(fadeTop, offset > 1);
	UI.SetShown(fadeBottom, offset < pane:GetRange() - 1);
	UI.SetShown(empty, #ids == 0);
end

-- ------------------------------------------------------------------ the page

function page:Refresh()
	if ( not self:IsVisible() ) then
		return;
	end
	self.stale = nil;
	local rows = self.GetRows();
	local selected, first;
	for _, row in ipairs(rows) do
		if ( #row.ids > 0 ) then
			first = first or row;
			if ( row.category.id == self.category ) then
				selected = row;
			end
		end
	end
	if ( not selected and first ) then
		-- the category went away with the search or the filter
		selected = first;
		self.category = first.category.id;
		selectedCard = nil;
		self.toTop = true;
	end
	local top = RefreshRows(rows);
	if ( self.showRow and top ) then
		list:Reveal(top, top + ROW_HEIGHT);
	end
	self.showRow = nil;
	RefreshCards(selected and selected.ids or {});
	RefreshSummary(false);
end

-- Open the window on one challenge, whatever the search and the filter hide.
function UI.OpenChallenge(id)
	if ( not Legacy.IsChallenge(id) or not UI.Open(UI.PAGE_CHALLENGES) ) then
		return false;
	end
	local challenge = Legacy.GetChallenge(id);
	if ( not IsVisible(challenge) ) then
		filter.earned, filter.incomplete = true, true;
		search = "";
		box:SetText("");
	end
	local category = challenge.category;
	local _, parent = GetCategoryInfo(category);
	while ( parent and parent ~= -1 ) do
		collapsed[parent] = nil;
		_, parent = GetCategoryInfo(parent);
	end
	page.category = category;
	selectedCard = id;
	page.reveal = id;
	page.showRow = true;
	Legacy.MarkCategoryViewed(category);
	page:Refresh();
	return true;
end

function UI.GetSelectedChallenge()
	return page:IsVisible() and selectedCard or nil;
end

page:SetScript("OnShow", function(self)
	if ( not self.category ) then
		local _, class = UnitClass("player");
		self.category = CLASS_CATEGORIES[class];
	end
	if ( self.category ) then
		Legacy.MarkCategoryViewed(self.category);
	end
	self:Refresh();
	RefreshSummary(true);
end);
page:SetScript("OnHide", function()
	CloseDropDownMenus();
end);

-- Progress comes in bursts, so the page draws at most once a frame.
page:RegisterEvent("CRITERIA_UPDATE");
page:RegisterEvent("ACHIEVEMENT_EARNED");
page:RegisterEvent("TRACKED_ACHIEVEMENT_UPDATE");
page:SetScript("OnEvent", function(self)
	self.stale = true;
end);
page:SetScript("OnUpdate", function(self)
	if ( self.stale ) then
		self:Refresh();
	end
end);

Legacy.Listen(function(event)
	if ( event == "STATE" or event == "DEFS" or event == "UNVIEWED" ) then
		page.stale = true;
	end
end);
