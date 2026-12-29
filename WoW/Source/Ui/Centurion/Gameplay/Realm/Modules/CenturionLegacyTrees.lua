-- CenturionLegacyTrees.lua - the Legacy window's third page: the perk trees.
--
-- The trees to choose from stand on the left, the chosen one fills the panel: its icon with the
-- points spent in it, and the perks where the server's table puts them. Clicking places points,
-- Apply sends them. What may be placed is decided in CenturionLegacyData.lua.

local Legacy = CenturionLegacy;
local UI = CenturionLegacyUI;

-- The server sends numbers only; names and pictures of its trees are the client's. The pictures are
-- round already.
local TREES = {
	[1187] = { name = "Professions", icon = UI.MEDIA .. "TreeProfessions" },
	[1188] = { name = "Adventure", icon = UI.MEDIA .. "TreeAdventure" },
	[1189] = { name = "Resourcefulness", icon = UI.MEDIA .. "TreeResourcefulness" },
};
local OTHER_TREE = { name = "Legacy Tree", icon = "Interface\\Icons\\INV_Misc_QuestionMark" };
local LOCK = "Interface\\LFGFrame\\UI-LFG-ICON-LOCK";

local NODE_SIZE = 50;
local MAX_RESULTS = 8;

local page = UI.NewPage(UI.PAGE_TREES, "Legacy Tree", "BgTrees");
UI.Trees = page;

local function TreeInfo(tree)
	return TREES[tree] or OTHER_TREE;
end

local panel = CreateFrame("Frame", nil, page);
panel:SetWidth(775);
panel:SetHeight(550);
panel:SetPoint("BOTTOMRIGHT", page, "BOTTOMRIGHT", -6, 8);

do
	local divider = page:CreateTexture(nil, "BORDER");
	divider:SetTexture(UI.WHITE);
	divider:SetVertexColor(0.66, 0.49, 0.26, 0.8);
	divider:SetWidth(2);
	divider:SetPoint("TOPLEFT", page, "TOPLEFT", 144, -28);
	divider:SetPoint("BOTTOMLEFT", page, "BOTTOMLEFT", 144, 9);
end

-- ------------------------------------------------------------------ points left

local points = CreateFrame("Frame", nil, page);
points:SetWidth(230);
points:SetHeight(44);
points:SetPoint("TOPLEFT", page, "TOPLEFT", 155, -34);
points:EnableMouse(true);
local pointsShield = UI.Shield(points, 32, 44, "GameFontNormal");
pointsShield:SetPoint("LEFT", points, "LEFT");
pointsShield.Points:SetText("");
local pointsText = UI.Text(points, "GameFontNormalLarge", "LEFT");
pointsText:SetPoint("LEFT", pointsShield, "RIGHT", 6, 0);
points:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_BOTTOMRIGHT");
	GameTooltip:SetText("Legacy Points", 1, 1, 1);
	if ( Legacy.HasTournamentPoints() ) then
		GameTooltip:AddLine("Tournament mode grants all " .. Legacy.GetCap()
			.. " perk points. Your account's reward track still uses earned progress.", nil, nil, nil, true);
	else
		GameTooltip:AddLine("Your account has earned " .. Legacy.GetEarned() .. ". Each of its characters can spend them, up to "
			.. Legacy.GetCap() .. ".", nil, nil, nil, true);
	end
	GameTooltip:Show();
end);
points:SetScript("OnLeave", function()
	GameTooltip:Hide();
end);

-- ------------------------------------------------------------------ the trees to choose from

local selector = CreateFrame("Frame", nil, page);
selector:SetWidth(142);
selector:SetHeight(230);
selector:SetPoint("TOPLEFT", page, "TOPLEFT", 2, -140);

local cards = {};
local function TreeCard(i)
	local card = cards[i];
	if ( card ) then
		return card;
	end
	card = CreateFrame("Button", nil, selector);
	card:SetWidth(142);
	card:SetHeight(93);
	card:SetPoint("TOP", selector, "TOP", 0, -(i - 1) * (93 + 15));
	card.Back = UI.Art(card, "BACKGROUND", "TreeCard", 142, 93);
	card.Back:SetPoint("CENTER", card, "CENTER");
	card.Glow = UI.Art(card, "BORDER", "TreeCardGlow", 142, 93);
	card.Glow:SetPoint("CENTER", card, "CENTER");
	card.Glow:SetBlendMode("ADD");
	card.Icon = card:CreateTexture(nil, "ARTWORK");
	card.Icon:SetWidth(56);
	card.Icon:SetHeight(56);
	card.Icon:SetPoint("CENTER", card, "CENTER", 0, 0);
	card.Ring = UI.Art(card, "OVERLAY", "Ring", 74, 74);
	card.Ring:SetPoint("CENTER", card.Icon, "CENTER");
	card:SetScript("OnClick", function(self)
		PlaySound("igCharacterInfoTab");
		page:SelectTree(self.tree);
	end);
	card:SetScript("OnEnter", function(self)
		self.Glow:Show();
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT", 0, -10);
		GameTooltip:SetText(TreeInfo(self.tree).name, 1, 1, 1);
		GameTooltip:AddLine(UI.Points(Legacy.GetSpent(self.tree)) .. " spent here.");
		GameTooltip:Show();
	end);
	card:SetScript("OnLeave", function(self)
		UI.SetShown(self.Glow, self.tree == page.tree);
		GameTooltip:Hide();
	end);
	cards[i] = card;
	return card;
end

-- ------------------------------------------------------------------ the chosen tree

local emblem = CreateFrame("Frame", nil, panel);
emblem:SetWidth(110);
emblem:SetHeight(110);
emblem:SetPoint("LEFT", panel, "LEFT", 55, 20);
local emblemIcon = emblem:CreateTexture(nil, "ARTWORK");
emblemIcon:SetWidth(100);
emblemIcon:SetHeight(100);
emblemIcon:SetPoint("CENTER", emblem, "CENTER");
local emblemRing = UI.Art(emblem, "OVERLAY", "Ring", 130, 130);
emblemRing:SetPoint("CENTER", emblem, "CENTER");
local emblemName = UI.Text(emblem, "GameFontNormalLarge", "CENTER");
emblemName:SetPoint("BOTTOM", emblem, "TOP", 0, 26);
local spent = CreateFrame("Frame", nil, emblem);
spent:SetWidth(36);
spent:SetHeight(36);
spent:SetPoint("CENTER", emblem, "BOTTOM", 0, -3);
UI.Art(spent, "BACKGROUND", "SpentCircle", 40, 40):SetPoint("CENTER", spent, "CENTER");
spent.Text = UI.Text(spent, "GameFontHighlightLarge", "CENTER");
spent.Text:SetPoint("CENTER", spent, "CENTER", 0, 0);

-- ------------------------------------------------------------------ perks

local function NodeName(node)
	return GetSpellInfo(node.spells[1] or 0) or "Perk";
end

-- The spell a perk's rank casts; an ordinary perk has one spell for all its ranks.
local function RankSpell(node, rank)
	return node.spells[math.max(1, math.min(rank, #node.spells))];
end

local function Missing(node)
	local gate, sources = Legacy.GetRequirements(node.id);
	local lines = {};
	if ( gate > 0 ) then
		lines[1] = "Spend " .. gate .. " more " .. (gate == 1 and "point" or "points") .. " in the perks before this column.";
	end
	if ( sources ) then
		local names = {};
		for i, source in ipairs(sources) do
			names[i] = NodeName(source);
		end
		lines[#lines + 1] = "Needs every rank of " .. table.concat(names, " or ") .. ".";
	end
	return lines;
end

local function NodeTooltip(button)
	local node = button.node;
	local rank = Legacy.GetRank(node.id);
	GameTooltip:SetOwner(button, "ANCHOR_RIGHT");
	GameTooltip:SetText(NodeName(node), 1, 1, 1);
	if ( not node.forSale ) then
		GameTooltip:AddLine(UI.SpellText(RankSpell(node, 1)), 1, 0.82, 0, true);
		GameTooltip:AddLine("Not available on this realm yet.", 1, 0.2, 0.2, true);
		GameTooltip:Show();
		return;
	end
	GameTooltip:AddLine(string.format(TOOLTIP_TALENT_RANK, rank, node.maxRanks), 1, 1, 1);
	local now, later = RankSpell(node, rank), RankSpell(node, rank + 1);
	GameTooltip:AddLine(UI.SpellText(now), 1, 0.82, 0, true);
	if ( rank > 0 and rank < node.maxRanks and later ~= now ) then
		GameTooltip:AddLine(" ");
		GameTooltip:AddLine(TOOLTIP_TALENT_NEXT_RANK, 1, 1, 1);
		GameTooltip:AddLine(UI.SpellText(later), 1, 0.82, 0, true);
	end
	if ( rank < node.maxRanks ) then
		for _, line in ipairs(Missing(node)) do
			GameTooltip:AddLine(line, 1, 0.2, 0.2, true);
		end
		if ( Legacy.CanPurchase(node.id) ) then
			GameTooltip:AddLine("Click to learn.", 0.45, 1, 0.45);
		end
	end
	if ( Legacy.CanRestore(node.id) ) then
		GameTooltip:AddLine("Shift-click to bring back the perks this took along.", 0.45, 1, 0.45, true);
	end
	if ( Legacy.CanRefund(node.id) ) then
		GameTooltip:AddLine("Right-click to take a point back.", 0.6, 0.6, 0.6);
	end
	GameTooltip:Show();
end

local function NodeClick(button, mouse)
	local id = button.node.id;
	if ( IsModifiedClick("CHATLINK") and ChatEdit_GetActiveWindow and ChatEdit_GetActiveWindow() ) then
		local link = GetSpellLink(RankSpell(button.node, Legacy.GetRank(id)));
		if ( link ) then
			ChatEdit_InsertLink(link);
		end
		return;
	end
	local done;
	if ( mouse == "RightButton" ) then
		done = Legacy.Refund(id);
	elseif ( IsShiftKeyDown() and Legacy.CanRestore(id) ) then
		done = Legacy.Restore(id);
	else
		done = Legacy.Purchase(id);
	end
	if ( done ) then
		PlaySound(mouse == "RightButton" and "igMainMenuOptionCheckBoxOff" or "igMainMenuOptionCheckBoxOn");
		NodeTooltip(button);
	end
end

local buttons = {};
local function NodeButton(i)
	local button = buttons[i];
	if ( button ) then
		return button;
	end
	button = CreateFrame("Button", nil, panel);
	button:SetWidth(NODE_SIZE);
	button:SetHeight(NODE_SIZE);
	button:RegisterForClicks("LeftButtonUp", "RightButtonUp");
	button.Glow = UI.Slices(button, "BACKGROUND", "Glow", 20, 20, 14, 14, 14, 14);
	button.Glow:SetBlendMode("ADD");
	button.Glow:SetVertexColor(1, 0.8, 0.35);
	button.Glow:Hide();
	button.Icon = button:CreateTexture(nil, "BORDER");
	button.Icon:SetAllPoints(button);
	button.Icon:SetTexCoord(0.06, 0.94, 0.06, 0.94);
	button.Edge = UI.Art(button, "ARTWORK", "IconGrey", 64, 64);
	button.Edge:SetPoint("CENTER", button, "CENTER");
	local light = button:CreateTexture(nil, "HIGHLIGHT");
	light:SetTexture(UI.WHITE);
	light:SetVertexColor(1, 0.95, 0.8, 0.2);
	light:SetAllPoints(button);
	local over = CreateFrame("Frame", nil, button);
	over:SetAllPoints(button);
	button.Lock = over:CreateTexture(nil, "ARTWORK");
	button.Lock:SetTexture(LOCK);
	button.Lock:SetWidth(30);
	button.Lock:SetHeight(30);
	button.Lock:SetPoint("CENTER", button, "CENTER", 2, 0);
	button.Box = UI.Art(over, "ARTWORK", "RankBox", 40, 20);
	button.Box:SetPoint("CENTER", button, "BOTTOMRIGHT", -2, 0);
	button.Rank = UI.Text(over, "GameFontNormalSmall", "CENTER");
	button.Rank:SetPoint("CENTER", button.Box, "CENTER", 0, 0);
	button:SetScript("OnClick", NodeClick);
	button:SetScript("OnEnter", NodeTooltip);
	button:SetScript("OnLeave", function()
		GameTooltip:Hide();
	end);
	buttons[i] = button;
	return button;
end

-- "maxed", "open" (a point can go in now, or already has) or "closed"
local function NodeLook(node)
	if ( node.forSale and Legacy.GetRank(node.id) >= node.maxRanks ) then
		return "maxed";
	elseif ( Legacy.GetRank(node.id) > 0 or Legacy.CanPurchase(node.id) ) then
		return "open";
	end
	return "closed";
end
page.NodeLook = NodeLook;

-- ------------------------------------------------------------------ arrows

local arrows = {};
local function Arrow(i)
	local arrow = arrows[i];
	if ( not arrow ) then
		arrow = { Line = UI.Art(panel, "BORDER", "EdgeLine", 16, 12), Head = UI.Art(panel, "ARTWORK", "EdgeHead", 18, 22) };
		arrows[i] = arrow;
	end
	return arrow;
end

local function DrawArrow(arrow, from, to)
	local start, stop = from.x / 10 + NODE_SIZE / 2 + 4, to.x / 10 - NODE_SIZE / 2 - 4;
	arrow.Line:ClearAllPoints();
	arrow.Line:SetPoint("LEFT", panel, "TOPLEFT", start, -from.y / 10);
	arrow.Line:SetWidth(math.max(1, stop - start - 12));
	arrow.Head:ClearAllPoints();
	arrow.Head:SetPoint("RIGHT", panel, "TOPLEFT", stop, -to.y / 10);
	local r, g, b = 0.45, 0.45, 0.45;
	if ( from.forSale and Legacy.GetRank(from.id) >= from.maxRanks ) then
		r, g, b = 1, 0.8, 0.25;
	end
	arrow.Line:SetVertexColor(r, g, b);
	arrow.Head:SetVertexColor(r, g, b);
	arrow.Line:Show();
	arrow.Head:Show();
end

-- ------------------------------------------------------------------ Apply, Undo, Reset

local apply = CreateFrame("Button", "CenturionLegacyApplyButton", panel, "UIPanelButtonTemplate");
apply:SetWidth(164);
apply:SetHeight(22);
apply:SetPoint("BOTTOM", panel, "BOTTOM", 0, 14);
apply:SetText("Apply Changes");
apply:SetScript("OnClick", function()
	if ( InCombatLockdown() ) then
		UIErrorsFrame:AddMessage(UI.RefusalText(8), 1, 0.1, 0.1, 1);
	elseif ( Legacy.Apply() ) then
		PlaySound("igMainMenuOptionCheckBoxOn");
	end
end);
local applyGlow = UI.Slices(apply, "BACKGROUND", "Glow", 16, 12, 12, 10, 12, 10);
applyGlow:SetBlendMode("ADD");
applyGlow:SetVertexColor(1, 0.8, 0.35);
applyGlow:Hide();
panel:SetScript("OnUpdate", function()
	if ( apply.glowing ) then
		applyGlow:SetAlpha(0.55 + 0.45 * math.sin(GetTime() * 4));
	end
end);

-- One button: Undo while there are changes, Reset otherwise.
local back = CreateFrame("Button", nil, panel);
back:SetWidth(26);
back:SetHeight(26);
back:SetPoint("LEFT", apply, "RIGHT", 14, 0);
back.Icon = UI.Art(back, "ARTWORK", "Reset", 26, 26);
back.Icon:SetAllPoints(back);
back.Light = UI.Art(back, "HIGHLIGHT", "Reset", 26, 26);
back.Light:SetAllPoints(back);
back.Light:SetBlendMode("ADD");
back:SetScript("OnClick", function()
	PlaySound("igMainMenuOptionCheckBoxOff");
	if ( Legacy.HasChanges() ) then
		Legacy.Undo();
	else
		Legacy.ResetTree(page.tree);
	end
end);
local function BackTooltip(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	if ( Legacy.HasChanges() ) then
		GameTooltip:SetText("Undo Changes", 1, 1, 1);
		GameTooltip:AddLine("Goes back to the perks you have learned.", nil, nil, nil, true);
	else
		GameTooltip:SetText("Reset Tree", 1, 1, 1);
		GameTooltip:AddLine("Takes every point out of this tree. Nothing is final until you apply it.", nil, nil, nil, true);
	end
	GameTooltip:Show();
end
back:SetScript("OnEnter", BackTooltip);
back:SetScript("OnLeave", function()
	GameTooltip:Hide();
end);

-- ------------------------------------------------------------------ search

local search = "";
local results = CreateFrame("Frame", nil, panel);
results:SetWidth(210);
results:Hide();
UI.Slices(results, "BACKGROUND", "Slot", 8, 8);
local rows = {};

-- Every perk whose name or text has the words in it, tree by tree.
function page.FindPerks(text)
	local found = {};
	text = string.lower(strtrim(text or ""));
	if ( text == "" ) then
		return found;
	end
	for _, tree in ipairs(Legacy.GetTrees()) do
		for _, node in ipairs(Legacy.GetNodes(tree.id)) do
			if ( UI.Matches(text, NodeName(node), UI.SpellText(node.spells[1])) ) then
				found[#found + 1] = node;
			end
		end
	end
	return found;
end

local box;
local function PickResult(node)
	page:SelectTree(node.tree);
	page.marked = node.id;
	results:Hide();
	box:ClearFocus();
	page:Refresh();
end

local function ShowResults()
	local found = page.FindPerks(search);
	for i = 1, math.max(#rows, math.min(#found, MAX_RESULTS)) do
		local row = rows[i];
		if ( not row ) then
			row = CreateFrame("Button", nil, results);
			row:SetWidth(202);
			row:SetHeight(24);
			row:SetPoint("TOPLEFT", results, "TOPLEFT", 4, -4 - (i - 1) * 24);
			row.Icon = row:CreateTexture(nil, "ARTWORK");
			row.Icon:SetWidth(18);
			row.Icon:SetHeight(18);
			row.Icon:SetPoint("LEFT", row, "LEFT", 4, 0);
			row.Text = UI.Text(row, "GameFontHighlightSmall", "LEFT");
			row.Text:SetPoint("LEFT", row.Icon, "RIGHT", 6, 0);
			row.Text:SetWidth(168);
			row.Text:SetHeight(12);
			local light = row:CreateTexture(nil, "HIGHLIGHT");
			light:SetTexture(UI.WHITE);
			light:SetVertexColor(1, 0.85, 0.5, 0.15);
			light:SetAllPoints(row);
			row:SetScript("OnClick", function(self)
				PickResult(self.node);
			end);
			rows[i] = row;
		end
		local node = i <= MAX_RESULTS and found[i];
		if ( node ) then
			local name, _, icon = GetSpellInfo(node.spells[1] or 0);
			row.node = node;
			row.Icon:SetTexture(icon);
			row.Text:SetText(name);
			row:Show();
		else
			row:Hide();
		end
	end
	results:SetHeight(8 + 24 * math.min(#found, MAX_RESULTS));
	UI.SetShown(results, #found > 0);
	return found;
end

box = UI.SearchBox("CenturionLegacyTreeSearch", panel, 210, function(text)
	search = string.lower(strtrim(text));
	page.marked = nil;
	ShowResults();
	page:Refresh();
end);
box:SetPoint("TOPRIGHT", panel, "TOPRIGHT", -14, -21);
results:SetPoint("TOPRIGHT", box, "BOTTOMRIGHT", 0, -2);
function box:OnAccept()
	local first = page.FindPerks(search)[1];
	if ( first ) then
		PickResult(first);
	end
end
box:SetScript("OnEditFocusGained", function()
	ShowResults();
end);
page.SearchBox = box;

-- ------------------------------------------------------------------ drawing

function page:SelectTree(tree)
	self.tree = tree;
	self.marked = nil;
	self:Refresh();
end

function page:Refresh()
	local trees = Legacy.GetTrees();
	local known;
	for _, tree in ipairs(trees) do
		known = known or tree.id == self.tree;
	end
	if ( not known ) then
		self.tree = trees[1] and trees[1].id;
	end

	for i = 1, math.max(#trees, #cards) do
		local card = TreeCard(i);
		local tree = trees[i];
		if ( tree ) then
			card.tree = tree.id;
			card.Icon:SetTexture(TreeInfo(tree.id).icon);
			UI.SetShown(card.Glow, tree.id == self.tree);
			card:Show();
		else
			card:Hide();
		end
	end
	if ( not self.tree ) then
		return;
	end

	local available = Legacy.GetAvailable();
	pointsText:SetText("Available points: " .. available);
	UI.Color(pointsText, available > 0 and UI.GREEN or UI.GOLD);

	emblemIcon:SetTexture(TreeInfo(self.tree).icon);
	emblemName:SetText(TreeInfo(self.tree).name);
	spent.Text:SetText(Legacy.GetSpent(self.tree));

	local found = {};
	for _, node in ipairs(page.FindPerks(search)) do
		found[node.id] = true;
	end
	local nodes = Legacy.GetNodes(self.tree);
	for i = 1, math.max(#nodes, #buttons) do
		local button = NodeButton(i);
		local node = nodes[i];
		if ( node ) then
			local look = NodeLook(node);
			local _, _, icon = GetSpellInfo(node.spells[1] or 0);
			button.node = node;
			button:ClearAllPoints();
			button:SetPoint("CENTER", panel, "TOPLEFT", node.x / 10, -node.y / 10);
			button.Icon:SetTexture(icon or OTHER_TREE.icon);
			button.Icon:SetDesaturated(look == "closed");
			UI.SetArt(button.Edge, look == "maxed" and "IconGold" or look == "open" and "IconGreen" or "IconGrey");
			button.Rank:SetText(Legacy.GetRank(node.id) .. "/" .. node.maxRanks);
			UI.Color(button.Rank, look == "maxed" and UI.GOLD or look == "open" and UI.GREEN or UI.DIM);
			UI.SetShown(button.Lock, look == "closed" and not Legacy.IsOpen(node.id));
			UI.SetShown(button.Rank, node.forSale);
			UI.SetShown(button.Box, node.forSale);
			button.Glow:SetShown(self.marked == node.id or (not self.marked and found[node.id]));
			button:Show();
			if ( GameTooltip:IsOwned(button) ) then
				NodeTooltip(button);
			end
		else
			button:Hide();
		end
	end

	local drawn = 0;
	for _, edge in ipairs(Legacy.GetEdges(self.tree)) do
		local from, to = Legacy.GetNode(edge.from), Legacy.GetNode(edge.to);
		-- every arrow of the server's trees runs along a row, to the right
		if ( from.y == to.y and from.x < to.x ) then
			drawn = drawn + 1;
			DrawArrow(Arrow(drawn), from, to);
		end
	end
	for i = drawn + 1, #arrows do
		arrows[i].Line:Hide();
		arrows[i].Head:Hide();
	end

	local changes = Legacy.HasChanges();
	apply:SetText(Legacy.IsCommitting() and "Applying..." or "Apply Changes");
	if ( changes ) then
		apply:Enable();
	else
		apply:Disable();
	end
	apply.glowing = changes;
	applyGlow:SetShown(changes);
	UI.SetArt(back.Icon, changes and "Undo" or "Reset");
	UI.SetArt(back.Light, changes and "Undo" or "Reset");
	UI.SetShown(back, changes or (not Legacy.IsCommitting() and Legacy.HasRanks(self.tree)));
	if ( back:IsShown() and GameTooltip:IsOwned(back) ) then
		BackTooltip(back);
	end
end

page:SetScript("OnShow", function(self)
	self:Refresh();
end);
-- Points placed but not applied stay until they are applied or undone, as on Forever.
page:SetScript("OnHide", function()
	results:Hide();
	GameTooltip:Hide();
end);

Legacy.Listen(function(event)
	if ( page:IsVisible() and (event == "STATE" or event == "DEFS" or event == "STAGED") ) then
		page:Refresh();
	end
end);
