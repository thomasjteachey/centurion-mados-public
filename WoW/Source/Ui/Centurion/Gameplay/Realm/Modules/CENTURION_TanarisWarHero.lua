-- CENTURION_TanarisWarHero: you as the hero of the War for Tanaris: your level and your powers, on top of
-- the map block, and the neutral camps that make you stronger, on the map. The server counts experience
-- and gives the powers as spells (tc-lplus Battlegrounds/Zones/TanarisWarHero.cpp).

local War = CenturionTanarisWar;
local Send, Tooltip = War.Send, War.Tooltip;

local FIRST_SPELL, RANKS, LAST_LEVEL, RECALL = 95550, 2, 5, 4;
local ICONS = { "Ability_Warrior_BattleShout", "INV_BannerPVP_02", "Spell_Fire_SelfDestruct", "Spell_Arcane_PortalStormWind" };
local BUTTON, SPACE = 42, 6;
local CAMPS = {                          -- by size: who, how many soldiers it takes, the skull's size on the map
	{ "Blisterpaw hyenas", 3, 11 }, { "Wastewander bandits", 5, 13 }, { "Dunemaul ogres", 7, 15 }, { "Raging Dune Smasher", 11, 19 },
};

local hero = { level = 1, experience = 0, needed = 0, points = 0, ranks = {}, back = nil };

local function Say(text)
	UIErrorsFrame:AddMessage(text, 1.0, 0.82, 0.0, 1.0);
end

-- ----------------------------------------------------- the strip over the map

local strip = CreateFrame("Frame", nil, War.mapBlock);
War.heroStrip = strip;
strip:SetWidth(4 * BUTTON + 3 * SPACE + 20);
strip:SetHeight(BUTTON + 34);
strip:SetPoint("BOTTOM", War.mapBlock, "TOP", 0, -6);
strip:EnableMouse(true);
strip:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
	tile = true, tileSize = 16, edgeSize = 12, insets = { left = 3, right = 3, top = 3, bottom = 3 } });
strip:SetBackdropColor(0.05, 0.05, 0.05, 0.85);
strip:SetBackdropBorderColor(0.6, 0.5, 0.3, 1);

local bar = CreateFrame("StatusBar", nil, strip);
bar:SetPoint("TOPLEFT", 8, -8);
bar:SetPoint("TOPRIGHT", -8, -8);
bar:SetHeight(14);
bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar");
bar:EnableMouse(true);
bar.back = bar:CreateTexture(nil, "BACKGROUND");
bar.back:SetAllPoints();
bar.back:SetTexture(0, 0, 0, 0.7);
bar.level = bar:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
bar.level:SetPoint("LEFT", 5, 0);
bar.count = bar:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
bar.count:SetPoint("RIGHT", -5, 0);
bar:SetScript("OnEnter", function(self)
	Tooltip("You are the hero", "Neutral camps and enemies who fall within 100 yards of you give experience. Each level makes you a little stronger and gives a point for a power below. When you fall you are back at your Core after a while, longer with every level.", nil, self);
end);
bar:SetScript("OnLeave", GameTooltip_Hide);
strip.bar = bar;

local function CanLearn(index)
	return index ~= RECALL and hero.points > 0 and (hero.ranks[index] or 0) < RANKS;
end

local function Learn(index)
	if ( CanLearn(index) ) then
		Send("LEARN:"..(index - 1));
		PlaySound("igMainMenuOptionCheckBoxOn");
	end
end

-- The spell's own tooltip, and below it what the point buys.
local function PowerTip(self)
	local index, rank = self.index, hero.ranks[self.index] or 0;
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetHyperlink("spell:"..(FIRST_SPELL + index - 1));
	if ( index == RECALL ) then
		if ( rank == 0 ) then
			GameTooltip:AddLine("You learn it at level "..LAST_LEVEL..".", 0.6, 0.6, 0.6, true);
		end
	elseif ( CanLearn(index) ) then
		GameTooltip:AddLine(rank == 0 and "Click to learn it." or "Click the + for its second rank.", 0.2, 1, 0.2, true);
	elseif ( rank == 0 ) then
		GameTooltip:AddLine("Each new level gives a point to learn a power.", 0.6, 0.6, 0.6, true);
	elseif ( rank < RANKS ) then
		GameTooltip:AddLine("A second point makes it stronger.", 0.6, 0.6, 0.6, true);
	else
		GameTooltip:AddLine("Second rank.", 1, 0.82, 0, true);
	end
	if ( rank > 0 ) then
		GameTooltip:AddLine("Drag it to an action bar to give it a key.", 0.6, 0.6, 0.6, true);
	end
	GameTooltip:Show();
end

local powers = {};
strip.powers = powers;
for index = 1, #ICONS do
	local button = War.CommandButton(1, 1, ICONS[index]);
	button.index = index;
	button:SetParent(strip);
	button:ClearAllPoints();
	button:SetPoint("BOTTOMLEFT", 10 + (index - 1) * (BUTTON + SPACE), 7);
	button:SetWidth(BUTTON);
	button:SetHeight(BUTTON);
	button.cooldown = CreateFrame("Cooldown", nil, button, "CooldownFrameTemplate");
	button.cooldown:ClearAllPoints();
	button.cooldown:SetPoint("TOPLEFT", 4, -4);
	button.cooldown:SetPoint("BOTTOMRIGHT", -4, 4);
	button.lit:SetVertexColor(1.0, 0.8, 0.2);
	button:RegisterForDrag("LeftButton");
	button:SetScript("OnDragStart", function()
		if ( (hero.ranks[index] or 0) > 0 ) then
			PickupSpell(GetSpellInfo(FIRST_SPELL + index - 1));
		end
	end);
	button:SetScript("OnClick", function()
		if ( (hero.ranks[index] or 0) == 0 ) then
			Learn(index);
		elseif ( SpellIsTargeting() ) then
			SpellStopTargeting();
		else
			CastSpellByID(FIRST_SPELL + index - 1);
		end
	end);
	button:SetScript("OnEnter", PowerTip);
	-- a point can go here: into the first rank, or the second beside a power that is there to be used
	button.more = CreateFrame("Button", nil, button);
	button.more:SetFrameLevel(button:GetFrameLevel() + 5);
	button.more:SetWidth(20);
	button.more:SetHeight(20);
	button.more:SetPoint("TOPRIGHT", 4, 4);
	button.more:SetNormalTexture("Interface\\Buttons\\UI-PlusButton-Up");
	button.more:SetPushedTexture("Interface\\Buttons\\UI-PlusButton-Down");
	button.more:SetHighlightTexture("Interface\\Buttons\\UI-PlusButton-Hilight", "ADD");
	button.more:SetScript("OnClick", function() Learn(index); end);
	button.more:SetScript("OnEnter", function() PowerTip(button); end);
	button.more:SetScript("OnLeave", GameTooltip_Hide);
	button.more:Hide();
	powers[index] = button;
end

local function DrawCooldowns()
	for index, button in ipairs(powers) do
		local start, duration = 0, 0;
		if ( (hero.ranks[index] or 0) > 0 ) then
			start, duration = GetSpellCooldown(GetSpellInfo(FIRST_SPELL + index - 1) or "");
		end
		if ( start and duration and start > 0 and duration > 0 ) then
			button.cooldown:SetCooldown(start, duration);
			button.cooldown:Show();
		else
			button.cooldown:Hide();
		end
	end
end
local cooldowns = CreateFrame("Frame", nil, strip);
cooldowns:RegisterEvent("SPELL_UPDATE_COOLDOWN");
cooldowns:SetScript("OnEvent", DrawCooldowns);

local function DrawBar()
	local back = hero.back and math.ceil(hero.back - GetTime());
	if ( back and back > 0 ) then
		bar:SetStatusBarColor(0.45, 0.1, 0.1);
		bar:SetMinMaxValues(0, 1);
		bar:SetValue(1);
		bar.level:SetText("Fallen");
		bar.count:SetText("Back in "..back.." sec");
		return;
	end
	bar:SetStatusBarColor(0.45, 0.25, 0.75);
	bar:SetMinMaxValues(0, math.max(1, hero.needed));
	bar:SetValue(hero.needed > 0 and hero.experience or 1);
	bar.level:SetText("Hero, level "..hero.level);
	bar.count:SetText(hero.needed > 0 and hero.experience.." / "..hero.needed or "");
end

local function DrawHero()
	DrawBar();
	for index, button in ipairs(powers) do
		local rank, learn = hero.ranks[index] or 0, CanLearn(index);
		button.icon:SetDesaturated(rank == 0 and not learn);
		button.icon:SetAlpha((rank > 0 or learn) and 1 or 0.5);
		button.count:SetText(rank > 1 and rank or "");
		War.Light(button, learn and rank == 0);
		if ( learn ) then
			button.more:Show();
		else
			button.more:Hide();
		end
	end
	DrawCooldowns();
end

function War.on.X(rest)
	local level, experience, needed, points, ranks, back = strsplit(":", rest);
	level = tonumber(level);
	if ( not level ) then
		return;
	end
	local grown = hero.heard and level > hero.level;
	hero.heard = true;
	hero.level, hero.experience, hero.needed, hero.points = level, tonumber(experience) or 0, tonumber(needed) or 0, tonumber(points) or 0;
	for index = 1, #ICONS do
		hero.ranks[index] = tonumber(string.sub(ranks or "", index, index)) or 0;
	end
	back = tonumber(back) or 0;
	hero.back = back > 0 and GetTime() + back or nil;
	if ( grown ) then
		Say("You are level "..level..(hero.points > 0 and ". Choose a power above the map." or "."));
		PlaySound("LEVELUPSOUND");
	end
	DrawHero();
end

-- --------------------------------------------------------- the camps on the map

local marks = {};
strip.camps = marks;

local function CampTip(self)
	local camp = self.camp;
	local info = CAMPS[camp.size];
	Tooltip(info[1], "Neutral. About "..info[2].." soldiers and you can beat "..(camp.size == 4 and "it" or "them")..". You gain experience if you are there; nobody comes back.\nRight-click: your soldiers attack.", nil, self);
end

function War.DrawCamps()
	for index = 1, math.max(#War.camps, #marks) do
		local camp, mark = War.camps[index], marks[index];
		if ( camp ) then
			local size = CAMPS[camp.size][3];
			if ( not mark ) then
				mark = War.MapMark(size + 4, CampTip);
				mark.icon = mark:CreateTexture(nil, "ARTWORK");
				mark.icon:SetTexture("Interface\\TargetingFrame\\UI-TargetingFrame-Skull");
				mark.icon:SetPoint("CENTER");
				marks[index] = mark;
			end
			mark.camp = camp;
			mark:SetWidth(size + 4);
			mark:SetHeight(size + 4);
			mark.icon:SetWidth(size);
			mark.icon:SetHeight(size);
			War.PlaceOnMap(mark, camp.x, camp.y);
		elseif ( mark ) then
			mark:Hide();
		end
	end
end

-- Only those still standing, as far as your side knows.
function War.on.N(rest)
	War.camps = {};
	for entry in string.gmatch(rest, "[^;]+") do
		local size, x, y, stands = strsplit(",", entry);
		size, x, y = tonumber(size), tonumber(x), tonumber(y);
		if ( stands == "1" and x and y and CAMPS[size] ) then
			table.insert(War.camps, { size = size, x = x, y = y, name = CAMPS[size][1], soldiers = CAMPS[size][2] });
		end
	end
	War.RedrawMap();
end

function War.ResetHero()
	hero.level, hero.experience, hero.needed, hero.points, hero.back, hero.heard = 1, 0, 0, 0, nil, nil;
	wipe(hero.ranks);
	War.camps = {};
	DrawHero();
end

local since = 0;
function War.UpdateHero(elapsed)
	since = since + elapsed;
	if ( since > 0.25 and hero.back ) then
		since = 0;
		DrawBar();
	end
	-- a button that waits for your choice breathes
	for _, button in ipairs(powers) do
		button.lit:SetAlpha(0.55 + 0.45 * math.sin(GetTime() * 4));
	end
end
