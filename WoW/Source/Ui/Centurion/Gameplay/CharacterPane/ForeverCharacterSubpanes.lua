-- Both journals pass the selection from GetCompanionInfo to SetCreature.
-- A summoned pet is available immediately. For a dismissed pet, ask the
-- realm which display Beast Rider would use, only while previewing it.
local BEAST_RIDER = -89799;
local function WatchBeastRider(model)
	local watcher = CreateFrame("Frame", nil, model);
	watcher:SetAllPoints();
	watcher:Hide();
	local empty = watcher:CreateFontString(nil, "OVERLAY", "GameFontHighlight");
	empty:SetPoint("CENTER");
	empty:SetText("No living pet");
	local display, dead, waiting;
	local function RefreshPet()
		display, waiting = nil, false;
		dead = UnitIsDead("pet");
		model:SetCreature(BEAST_RIDER);
		if dead then empty:Show(); return; end
		empty:Hide();
		-- The pet token may refer to a vehicle or charm instead.
		local file = model:GetModel();
		if type(file) == "string" then return; end
		local name = UnitName("player");
		if name then
			waiting = true;
			SendAddonMessage("CCGAMEREQ", "BEASTRIDER", "WHISPER", name);
		end
	end
	watcher:SetScript("OnShow", function(self)
		self:RegisterEvent("CHAT_MSG_ADDON");
		self:RegisterEvent("UNIT_PET");
		self:RegisterEvent("UNIT_HEALTH");
		self:RegisterEvent("UNIT_MODEL_CHANGED");
		self:RegisterEvent("PET_STABLE_UPDATE");
		RefreshPet();
	end);
	watcher:SetScript("OnHide", function(self)
		self:UnregisterAllEvents();
		display, waiting = nil, false;
	end);
	watcher:SetScript("OnEvent", function(self, event, unit, text)
		if event == "CHAT_MSG_ADDON" then
			if not waiting or unit ~= "CCGAME" or not text then return; end
			local id = tonumber(string.match(text, "^BEASTRIDER:(%d+)$"));
			if not id then return; end
			display, waiting = id, false;
			model:SetCreature(BEAST_RIDER, display);
			if id == 0 then empty:Show(); else empty:Hide(); end
		elseif (event == "UNIT_PET" and unit == "player") or event == "PET_STABLE_UPDATE"
			or (unit == "pet" and (event == "UNIT_MODEL_CHANGED" or UnitIsDead("pet") ~= dead)) then
			RefreshPet();
		end
	end);
	return function(creature)
		if creature ~= BEAST_RIDER then
			watcher:Hide();
		elseif not watcher:IsShown() then
			watcher:Show();
		elseif display then
			model:SetCreature(BEAST_RIDER, display);
		end
	end
end

if CompanionModelFrame then
	local watch = WatchBeastRider(CompanionModelFrame);
	hooksecurefunc("PetPaperDollFrame_UpdateCompanionPreview", function()
		local pane = PetPaperDollFrameCompanionFrame;
		watch(pane.mode == "MOUNT" and pane.idMount);
	end);
end

-- The Forever side panes translate the 3.3.5 client lists to the same
-- scrollable rows and selection-driven detail pane used by the character UI.
function CenturionForeverCreateSubpanes(window, ui)
	local Size, Sprite, Label, Paint = ui.Size, ui.Sprite, ui.Label, ui.Paint;
	local Button, Show = ui.Button, ui.Show;
	local LEFT, RIGHT, HEIGHT = 398, 233, 464;
	-- The window's border covers the panels' first 16 units, and the left one's first 18 from the side.
	local LIST_LEFT, LIST_TOP, LIST_WIDTH, ROW_HEIGHT, VISIBLE = 22, 50, LEFT - 32, 28, 14;
	local SCROLL_SPACE, CAP_WIDTH = 18, 10;

	local left = CreateFrame("Frame", "CenturionForeverSubpanes", window);
	Size(left, LEFT, HEIGHT);
	left:SetPoint("TOPLEFT", 0, -24);
	left:Hide();
	left:EnableMouseWheel(true);
	ui.Backdrop(left, "PreviewBackground", "BACKGROUND", 13, 0, 3, 8);
	local list = CreateFrame("Frame", nil, left);
	Size(list, LIST_WIDTH, ROW_HEIGHT * VISIBLE);
	list:SetPoint("TOPLEFT", LIST_LEFT, -LIST_TOP);
	Sprite(list, "ListRule", "ARTWORK", LIST_WIDTH, 8, "TOP", 0, 5);
	Sprite(list, "ListRule", "ARTWORK", LIST_WIDTH, 8, "BOTTOM", 0, -5);

	local right = CreateFrame("Frame", "CenturionForeverSubpaneDetails", window);
	Size(right, RIGHT, HEIGHT);
	right:SetPoint("TOPLEFT", LEFT, -24);
	right:Hide();
	ui.Backdrop(right, "StatsBackground", "BACKGROUND", -3, 0, 3, 8);
	Sprite(right, "StatsBanner", "BORDER", RIGHT, 85, "TOPLEFT", -3, 0);
	Sprite(right, "Divider", "OVERLAY", 10, HEIGHT - 26, "TOPLEFT", -5, -16);
	Sprite(right, "ListRule", "ARTWORK", 205, 8, "TOP", 0, -82);

	local detailName = Label(right, "GameFontNormalLarge", "TOP", -3, -29);
	detailName:SetWidth(RIGHT - 24);
	local detailValue = right:CreateFontString(nil, "ARTWORK", "GameFontHighlight");
	detailValue:SetPoint("TOP", detailName, "BOTTOM", 0, -6);
	local description = Label(right, "GameFontHighlightSmall", "TOPLEFT", 19, -123);
	description:SetWidth(RIGHT - 38);
	description:SetHeight(126);
	description:SetJustifyH("LEFT");
	description:SetJustifyV("TOP");

	local function Bar(parent, width, height, point, x, y)
		local bar = CreateFrame("StatusBar", nil, parent);
		Size(bar, width, height);
		bar:SetPoint(point, parent, point, x, y);
		bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar");
		local background = bar:CreateTexture(nil, "BACKGROUND");
		background:SetAllPoints();
		background:SetTexture(0.06, 0.043, 0.029, 1);
		local border = Sprite(bar, "StatStripe", "BORDER", width, height + 4, "CENTER", 0, 0);
		border:SetAlpha(0.46);
		local text = Label(bar, "GameFontHighlightSmall", "CENTER", 0, 0);
		bar.text = text;
		return bar;
	end

	local detailBar = Bar(right, 180, 20, "TOP", 0, -94);
	local checks, mode, selected = {}, "character", {};
	local records, rowFrames, statsOpen = {}, {}, {};
	local reputationFilter = "all";
	local Refresh, Render;
	local unlearn = Button(right, "Heading", 156, 26, 38, -266, UNLEARN or "Unlearn", function(self)
		local dialog = StaticPopup_Show("UNLEARN_SKILL", self.entry.name);
		if dialog then dialog.data = self.entry.unlearn; end
	end);
	Label(unlearn, "GameFontHighlight", "CENTER", 0, 0):SetText(UNLEARN or "Unlearn");

	local function SetBar(bar, entry)
		bar:SetMinMaxValues(0, math.max(1, entry.maximum));
		bar:SetValue(math.min(entry.maximum, math.max(0, entry.current)));
		bar:SetStatusBarColor(unpack(entry.color));
		bar.text:SetText(entry.value);
	end

	local function UseCompanion(entry)
		local _, _, spell, _, active = GetCompanionInfo(entry.kind, entry.index);
		if spell ~= entry.key then Refresh(); return; end
		-- This window's setting is a saved variable, so CallCompanion may be refused here.
		if entry.kind == "MOUNT" then SummonMount(spell); return; end
		if active then DismissCompanion(entry.kind); else CallCompanion(entry.kind, entry.index); end
	end

	local collection = CreateFrame("Frame", nil, right);
	collection:SetAllPoints();
	local model = CreateFrame("PlayerModel", nil, collection);
	Size(model, RIGHT - 28, 240);
	model:SetPoint("TOP", 0, -97);
	local watch = WatchBeastRider(model);
	local rotation, dragX = 0;
	local function StopRotation(self)
		dragX = nil;
		self:SetScript("OnUpdate", nil);
	end
	local function Rotate(self)
		if not IsMouseButtonDown("LeftButton") then StopRotation(self); return; end
		local x = GetCursorPosition();
		rotation = rotation + (x - dragX) / 90;
		dragX = x;
		self:SetRotation(rotation);
	end
	model:EnableMouse(true);
	model:SetScript("OnMouseDown", function(self, button)
		if button ~= "LeftButton" or CursorHasItem() then return; end
		dragX = GetCursorPosition();
		self:SetScript("OnUpdate", Rotate);
	end);
	model:SetScript("OnMouseUp", function(self, button)
		if button == "LeftButton" then StopRotation(self); end
	end);
	model:SetScript("OnHide", StopRotation);
	local summon = Button(collection, "Heading", 156, 26, 38, -352, "Summon or dismiss",
		function(self) UseCompanion(self.entry); end);
	local action = Label(summon, "GameFontHighlight", "CENTER", 0, 0);

	local function ShowDetail(entry)
		Show(collection, entry and entry.kind);
		if not entry then
			right:Hide();
			return;
		end
		detailName:SetText(entry.name);
		detailValue:SetText(entry.detailValue or entry.value);
		if entry.kind then
			if not summon.entry or summon.entry.key ~= entry.key then
				StopRotation(model);
				rotation = 0;
			end
			summon.entry = entry;
			model:ClearModel();
			if entry.creature then model:SetCreature(entry.creature); end
			model:SetRotation(rotation);
			watch(entry.creature);
			local mount = entry.kind == "MOUNT";
			if entry.active then
				action:SetText(mount and BINDING_NAME_DISMOUNT or PET_DISMISS);
			else
				action:SetText(mount and MOUNT or SUMMON);
			end
		end
		description:SetText(entry.description or "");
		unlearn.entry = entry;
		Show(unlearn, entry.unlearn);
		if entry.maximum then
			SetBar(detailBar, entry);
			detailBar:Show();
		else
			detailBar:Hide();
		end
		for i, check in ipairs(checks) do
			local setting = entry.options and entry.options[i];
			check:SetScript("OnClick", nil);
			if setting then
				check.text:SetText(setting.label);
				check:SetChecked(setting.checked);
				if setting.disabled then check:Disable(); else check:Enable(); end
				check:SetScript("OnClick", function(self)
					setting.change(self:GetChecked() and true or false);
					Refresh();
				end);
				check:Show();
			else
				check:Hide();
			end
		end
		right:Show();
	end

	for i = 1, 3 do
		local check = CreateFrame("CheckButton", nil, right);
		Size(check, 25, 25);
		check:SetPoint("TOPLEFT", 23, -252 - (i - 1) * 32);
		Sprite(check, "Checkbox", "BACKGROUND", 25, 25, "CENTER", 0, 0);
		local mark = Sprite(check, "Checkmark", "ARTWORK", 25, 25, "CENTER", 0, 0);
		check:SetCheckedTexture(mark);
		check.text = Label(check, "GameFontHighlight", "LEFT", 31, 0);
		checks[i] = check;
	end

	local bar = CreateFrame("Slider", nil, left);
	Size(bar, 9, ROW_HEIGHT * VISIBLE - 22);
	bar:SetPoint("TOPRIGHT", list, "TOPRIGHT", -3, -11);
	bar:SetOrientation("VERTICAL");
	bar:SetMinMaxValues(0, 0);
	bar:SetValueStep(1);
	bar:SetThumbTexture(Sprite(bar, "ScrollThumb", "ARTWORK", 7, 58, "TOP", 0, 0));
	bar:SetScript("OnValueChanged", function() Render(); end);
	local function Scroll(distance)
		local _, maximum = bar:GetMinMaxValues();
		bar:SetValue(math.max(0, math.min(maximum, bar:GetValue() + distance)));
	end
	left:SetScript("OnMouseWheel", function(_, delta)
		if mode ~= "pvp" then Scroll(-delta * 3); end
	end);
	local up = Button(left, "ScrollUp", 16, 11, LIST_LEFT + LIST_WIDTH - 15, -LIST_TOP, "Scroll up", function() Scroll(-1); end);
	local down = Button(left, "ScrollDown", 16, 11, LIST_LEFT + LIST_WIDTH - 15, -LIST_TOP - ROW_HEIGHT * VISIBLE + 11,
		"Scroll down", function() Scroll(1); end);

	local empty = Label(list, "GameFontDisable", "TOP", 0, -34);
	empty:SetText("No entries");

	local function Choose(row, button)
		local entry = row.entry;
		if not entry then return; end
		if button == "RightButton" then
			if entry.kind == "MOUNT" then
				CenturionMounts.ShowMenu(entry.key);
			elseif entry.kind then
				UseCompanion(entry);
			end
			return;
		end
		if entry.details then
			selected[mode] = selected[mode] ~= entry.key and entry.key or nil;
			if entry.select then entry.select(selected[mode] ~= nil); end
		elseif entry.expand then
			entry.expand();
		end
		Refresh();
	end

	local function RowFill(row, key, layer, inset)
		local texture = row:CreateTexture(nil, layer);
		Paint(texture, key);
		texture:SetPoint("TOPLEFT", row, "TOPLEFT", inset, 0);
		texture:SetPoint("BOTTOMRIGHT", row, "BOTTOMRIGHT", -inset, 0);
		return texture;
	end

	for i = 1, VISIBLE do
		local row = CreateFrame("Button", nil, list);
		Size(row, LIST_WIDTH, ROW_HEIGHT);
		row:SetPoint("TOPLEFT", 0, -(i - 1) * ROW_HEIGHT);
		-- Preserve the bevel and shadow at both ends of the 64px atlas strip.
		row.groupLeft = Sprite(row, "GroupBarLeft", "BACKGROUND", CAP_WIDTH, ROW_HEIGHT, "LEFT", 0, 0);
		row.groupMiddle = RowFill(row, "GroupBarMiddle", "BACKGROUND", CAP_WIDTH);
		row.groupRight = Sprite(row, "GroupBarRight", "BACKGROUND", CAP_WIDTH, ROW_HEIGHT, "RIGHT", 0, 0);
		row.stripe = RowFill(row, "StatStripe", "BACKGROUND", 0);
		row.highlight = row:CreateTexture(nil, "BORDER");
		row.highlight:SetAllPoints();
		row.highlight:SetTexture(1, 0.86, 0.6, 0.17);
		row.toggle = CreateFrame("Button", nil, row);
		Size(row.toggle, 24, ROW_HEIGHT);
		row.arrow = Sprite(row.toggle, "GroupClosed", "ARTWORK", 21, 21, "CENTER", 0, 0);
		row.toggle:SetScript("OnClick", function()
			if row.entry and row.entry.expand then row.entry.expand(); Refresh(); end
		end);
		row.icon = row:CreateTexture(nil, "ARTWORK");
		Size(row.icon, 20, 20);
		row.icon:SetPoint("LEFT", 11, 0);
		row.star = CenturionMounts.CreateStar(row, 13);
		row.star:SetPoint("CENTER", row.icon, "TOPLEFT", 1, -2);
		row.label = Label(row, "GameFontHighlight", "LEFT", 12, 0);
		row.label:SetJustifyH("LEFT");
		row.value = Label(row, "GameFontHighlight", "RIGHT", -9, 0);
		row.progress = Bar(row, 143, 17, "RIGHT", -7, 0);
		row:RegisterForClicks("LeftButtonUp", "RightButtonUp");
		row:RegisterForDrag("LeftButton");
		row:SetScript("OnDragStart", function(self)
			local entry = self.entry;
			if entry and entry.kind then PickupCompanion(entry.kind, entry.index); end
		end);
		row:SetScript("OnClick", Choose);
		row:SetScript("OnEnter", function(self)
			self.highlight:Show();
			local entry = self.entry;
			if not entry or entry.expand then return; end
			GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
			if entry.tooltip then
				entry.tooltip(GameTooltip);
			else
				GameTooltip:SetText(entry.name);
				if entry.description and entry.description ~= "" then
					GameTooltip:AddLine(entry.description, 1, 0.82, 0, true);
				end
				if entry.detailValue then GameTooltip:AddLine(entry.detailValue, 1, 1, 1); end
			end
			GameTooltip:Show();
		end);
		row:SetScript("OnLeave", function(self)
			Show(self.highlight, self.entry and self.entry.details and selected[mode] == self.entry.key);
			GameTooltip_Hide();
		end);
		rowFrames[i] = row;
	end

	Render = function()
		local offset = math.floor(bar:GetValue());
		local width = LIST_WIDTH - (#records > VISIBLE and SCROLL_SPACE or 0);
		local valueWidth = mode == "statistics" and 108 or 76;
		for i, row in ipairs(rowFrames) do
			local entry = records[offset + i];
			row.entry = entry;
			if entry then
				local header = not not entry.expand;
				row:SetWidth(width);
				Show(row.groupLeft, header);
				Show(row.groupMiddle, header);
				Show(row.groupRight, header);
				Show(row.stripe, not header and (offset + i) % 2 == 1);
				Show(row.highlight, entry.details and entry.key == selected[mode]);
				Show(row.toggle, header);
				local indent = entry.indent or 0;
				if header then
					row.toggle:SetPoint("LEFT", row, "LEFT", 5 + indent, 0);
					Paint(row.arrow, entry.open and "GroupOpen" or "GroupClosed");
				end
				Show(row.icon, entry.icon);
				if entry.icon then row.icon:SetTexture(entry.icon); end
				Show(row.star, entry.favorite);
				local inset = header and 31 or entry.icon and 37 or 12;
				row.label:SetPoint("LEFT", row, "LEFT", inset + indent, 0);
				local rightWidth = entry.maximum and 156 or entry.value and (valueWidth + 14) or 12;
				row.label:SetWidth(width - inset - indent - rightWidth);
				row.label:SetText(entry.name);
				row.label:SetTextColor(1, header and 0.82 or 1, header and 0 or 1);
				row.value:SetText(entry.maximum and "" or entry.value);
				row.value:SetWidth(valueWidth);
				row.value:SetJustifyH("RIGHT");
				if entry.maximum then SetBar(row.progress, entry); end
				Show(row.progress, entry.maximum);
				row:Show();
			else
				row:Hide();
			end
		end
	end

	local function ReputationRows()
		local result = {};
		local sex = UnitSex("player");
		for i = 1, GetNumFactions() do
			local name, info, rank, lo, hi, value, atWar, canWar, group, closed, hasRep, watched, child = GetFactionInfo(i);
			local inactive = IsFactionInactive(i);
			if name and (group or reputationFilter == "all" or not inactive) then
				local entry = {name = name, key = name, indent = child and 12 or 0};
				if group then
					entry.open = not closed;
					entry.expand = function()
						if closed then ExpandFactionHeader(i); else CollapseFactionHeader(i); end
					end;
				end
				if not group or hasRep then
					local tier = GetText("FACTION_STANDING_LABEL"..rank, sex);
					local color = FACTION_BAR_COLORS[rank] or NORMAL_FONT_COLOR;
					entry.maximum, entry.current = hi - lo, value - lo;
					entry.color = {color.r, color.g, color.b};
					entry.value = tier;
					entry.details = true;
					entry.description = info;
					entry.detailValue = ("%d / %d"):format(entry.current, entry.maximum);
					entry.select = function(on) SetSelectedFaction(on and i or 0); end;
					entry.options = {
						{label = AT_WAR or "At War", checked = atWar, disabled = not canWar, change = function()
							FactionToggleAtWar(i);
						end},
						{label = SHOW_AS_XP_BAR or "Show as Experience Bar", checked = watched, change = function(on)
							SetWatchedFactionIndex(on and i or 0);
						end},
						{label = MOVE_TO_INACTIVE or "Move to Inactive", checked = inactive, change = function(on)
							if on then SetFactionInactive(i); else SetFactionActive(i); end
						end},
					};
				end
				result[#result + 1] = entry;
			end
		end
		return result;
	end

	local function SkillRows()
		local result = {};
		for i = 1, GetNumSkillLines() do
			local name, group, expanded, rank, bonus, modifier, cap, abandonable, _, _, _, _, info = GetSkillLineInfo(i);
			if name then
				local entry = {name = name, key = name};
				if group then
					entry.open = expanded;
					entry.expand = function()
						if expanded then CollapseSkillHeader(i); else ExpandSkillHeader(i); end
					end;
				else
					entry.details, entry.description = true, info;
				entry.unlearn = abandonable and i or nil;
					entry.current = rank + (bonus or 0) + (modifier or 0);
					entry.maximum = cap;
					entry.value = ("%d / %d"):format(entry.current, cap);
					entry.color = {0.26, 0.44, 0.72};
					entry.select = function(on) if on then SetSelectedSkill(i); end end;
				end
				result[#result + 1] = entry;
			end
		end
		return result;
	end

	local function CurrencyRows()
		local result = {};
		for i = 1, GetCurrencyListSize() do
			local name, group, expanded, inactive, watched, amount, special, icon, item = GetCurrencyListInfo(i);
			if name then
				local entry = {name = name, key = item and item > 0 and item or name};
				if group then
					entry.open = expanded;
					entry.expand = function() ExpandCurrencyList(i, expanded and 0 or 1); end;
				else
				if special == 1 then icon = "Interface\\PVPFrame\\PVP-ArenaPoints-Icon"; end
				if special == 2 then icon = "Interface\\TargetingFrame\\UI-PVP-"..UnitFactionGroup("player"); end
				entry.details, entry.icon, entry.value = true, icon, amount or 0;
				if item and item > 0 then
					entry.tooltip = function(tip) tip:SetHyperlink("item:"..item); end;
				end
					entry.options = {
						{label = SHOW_ON_BACKPACK or "Show on Backpack", checked = watched, change = function(on)
							SetCurrencyBackpack(i, on and 1 or 0);
						end},
						{label = MOVE_TO_INACTIVE or "Move to Inactive", checked = inactive, change = function(on)
							SetCurrencyUnused(i, on and 1 or 0);
						end},
					};
				end
				result[#result + 1] = entry;
			end
		end
		return result;
	end

	local collectionOpen = { MOUNT = true, CRITTER = true };
	local function CollectionRows()
		local result = {};
		local function Group(kind, title)
			local count = GetNumCompanions(kind);
			if count == 0 then return; end
			local open = collectionOpen[kind];
			result[#result + 1] = {
				name = title, value = count, open = open,
				expand = function() collectionOpen[kind] = not open; end,
			};
			if not open then return; end
			for index = 1, count do
				local creature, name, spell, icon, active = GetCompanionInfo(kind, index);
				if spell then
					result[#result + 1] = {
						name = name or GetSpellInfo(spell) or UNKNOWN, icon = icon, key = spell,
						kind = kind, index = index, creature = creature, active = active,
						favorite = kind == "MOUNT" and CenturionMounts.IsFavorite(spell),
						value = active and (ACTIVE or "Active") or "", details = true, detailValue = title,
						tooltip = function(tip) tip:SetHyperlink("spell:"..spell); end,
					};
				end
			end
		end
		Group("MOUNT", MOUNTS or "Mounts");
		Group("CRITTER", COMPANIONS or "Companions");
		return result;
	end

	local function StatisticRows()
		local result, children, present = {}, {}, {};
		local ids = GetStatisticsCategoryList() or {};
		for _, id in ipairs(ids) do present[id] = true; end
		for _, id in ipairs(ids) do
			local _, parent = GetCategoryInfo(id);
			parent = present[parent] and parent ~= id and parent or 0;
			children[parent] = children[parent] or {};
			table.insert(children[parent], id);
		end
		local function makeGroup(id, depth)
			local name = GetCategoryInfo(id);
			local open = statsOpen[id];
			result[#result + 1] = {
				name = name, key = id, open = open, indent = depth * 12,
				expand = function() statsOpen[id] = not open; end,
			};
			if not open then return; end
			for index = 1, GetCategoryNumAchievements(id) do
				local achievement, item, _, _, _, _, _, info = GetAchievementInfo(id, index);
				if achievement and item then
					result[#result + 1] = {
						name = item, value = GetStatistic(achievement) or "--", description = info,
						indent = (depth + 1) * 12,
					};
				end
			end
			for _, child in ipairs(children[id] or {}) do makeGroup(child, depth + 1); end
		end
		for _, id in ipairs(children[0] or {}) do makeGroup(id, 0); end
		return result;
	end

	local filter = Button(left, "DropField", 105, 24, 283, -21, "Reputation filter", function(self)
		ToggleDropDownMenu(1, nil, self.menu, self, 0, 0);
	end);
	filter.text = Label(filter, "GameFontHighlightSmall", "LEFT", 10, 0);
	filter.text:SetText(ALL or "All");
	filter.menu = CreateFrame("Frame", "CenturionForeverReputationFilter", left, "UIDropDownMenuTemplate");
	UIDropDownMenu_Initialize(filter.menu, function()
		for _, choice in ipairs({ {"all", ALL or "All"}, {"active", "Active"} }) do
			local key, text = choice[1], choice[2];
			local item = UIDropDownMenu_CreateInfo();
			item.text, item.checked = text, reputationFilter == key;
			item.func = function()
				reputationFilter = key;
				filter.text:SetText(text);
				Refresh();
			end;
			UIDropDownMenu_AddButton(item);
		end
	end, "MENU");

	local random = CenturionMounts.CreateRandomButton(left, 24);
	random:SetPoint("TOPRIGHT", -12, -21);
	Label(random, "GameFontNormal", "RIGHT", -31, 0):SetText(random.title);

	local honor = CreateFrame("Frame", nil, left);
	honor:SetAllPoints();
	local faction = UnitFactionGroup("player") == "Horde" and "HonorHordeMedal" or "HonorAllianceMedal";
	Sprite(honor, "HonorGlow", "BACKGROUND", 230, 230, "TOP", 0, -93);
	Sprite(honor, "HonorRing", "BORDER", 230, 201, "TOP", 0, -112);
	Sprite(honor, faction, "ARTWORK", 78, 78, "TOP", 0, -174);
	Sprite(honor, "HonorLevel", "BACKGROUND", 345, 61, "TOP", 0, -49);
	local honorTitle = Label(honor, "GameFontHighlightLarge", "TOP", 0, -64);
	honorTitle:SetText(HONOR or "Honor");
	local honorAmount = Label(honor, "GameFontNormalLarge", "TOP", 0, -307);
	local honorStats = Label(honor, "GameFontHighlight", "TOP", 0, -337);
	local bg = Button(honor, "Heading", 169, 27, (LEFT - 169) / 2, -413, BATTLEGROUNDS or "Battlegrounds",
		function() TogglePVPFrame(); end);
	Label(bg, "GameFontHighlight", "CENTER", 0, 0):SetText(BATTLEGROUNDS or "Battlegrounds");

	local providers = {reputation = ReputationRows, skills = SkillRows, currency = CurrencyRows,
		statistics = StatisticRows, collections = CollectionRows};
	Refresh = function()
		local provider = providers[mode];
		if mode == "pvp" then
			honorAmount:SetFormattedText("%s  %s", GetHonorCurrency(), HONOR or "Honor");
			honorStats:SetFormattedText("%s  %d\n%s  %d", "Lifetime Honorable Kills",
				GetPVPLifetimeStats() or 0, "Arena Points", GetArenaCurrency());
			return;
		end
		if not provider then return; end
		records = provider();
		local current;
		for _, entry in ipairs(records) do
			if entry.details and entry.key == selected[mode] then current = entry; break; end
		end
		if not current then selected[mode] = nil; end
		ShowDetail(current);
		local maximum = math.max(0, #records - VISIBLE);
		bar:SetMinMaxValues(0, maximum);
		bar:SetValue(math.min(bar:GetValue(), maximum));
		Show(bar, maximum > 0);
		Show(up, maximum > 0);
		Show(down, maximum > 0);
		empty:SetText(mode == "collections" and "No mounts or companion pets learned yet." or "No entries");
		Show(empty, #records == 0);
		Render();
		ui.Resize();
	end

	local updates = {
		UPDATE_FACTION = "reputation", SKILL_LINES_CHANGED = "skills",
		CURRENCY_DISPLAY_UPDATE = "currency", CRITERIA_UPDATE = "statistics",
		HONOR_CURRENCY_UPDATE = "pvp", PLAYER_PVP_RANK_CHANGED = "pvp",
		COMPANION_LEARNED = "collections", COMPANION_UNLEARNED = "collections", COMPANION_UPDATE = "collections",
	};
	for event in pairs(updates) do left:RegisterEvent(event); end
	left:SetScript("OnEvent", function(_, event)
		if left:IsVisible() and mode == updates[event] then Refresh(); end
	end);

	local controller = {};
	function controller:HasDetails() return mode ~= "character" and right:IsShown(); end
	function controller:Select(nextMode)
		local changed = mode ~= nextMode;
		mode = nextMode;
		if changed then bar:SetValue(0); end
		Show(left, mode ~= "character");
		Show(honor, mode == "pvp");
		Show(list, mode ~= "pvp");
		Show(filter, mode == "reputation");
		Show(random, mode == "collections");
		if mode == "pvp" or mode == "character" then
			right:Hide();
			bar:Hide();
			up:Hide();
			down:Hide();
		end
		if mode ~= "character" then Refresh(); end
	end
	return controller;
end
