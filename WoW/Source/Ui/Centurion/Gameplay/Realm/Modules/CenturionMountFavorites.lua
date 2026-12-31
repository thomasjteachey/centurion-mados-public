-- Favorite mounts and the Summon Random Favorite Mount button, as in retail's
-- mount journal. Both Pets & Mounts windows use this file: the stock grid
-- (hooked below) and the Forever list (ForeverCharacterSubpanes.lua).
-- SetFavoriteMounts makes the client sort favorites to the front of the list.

CENTURION_MOUNT_FAVORITES = {}; -- saved for the account: [spell ID] = true

local TITLE = "Summon Random Favorite Mount";
local COMMAND = "/randommount";
local ICON = "Ability_Mount_RidingHorse";
local STAR = "Interface\\TargetingFrame\\UI-RaidTargetingIcon_1";
local ACCOUNT_MACROS, CHARACTER_MACROS = 36, 18;

BINDING_HEADER_CENTURIONMOUNT = "Mounts";
BINDING_NAME_CENTURIONMOUNT_RANDOM = TITLE;

CenturionMounts = {};
local M = CenturionMounts;

local function Complain(text)
	UIErrorsFrame:AddMessage(text, 1, 0.1, 0.1, 1);
end

local function FindMount(spell)
	for index = 1, GetNumCompanions("MOUNT") do
		local _, _, id, _, active = GetCompanionInfo("MOUNT", index);
		if id == spell then return index, active; end
	end
end

function M.IsFavorite(spell)
	return spell and CENTURION_MOUNT_FAVORITES[spell] == true;
end

function M.SetFavorite(spell, on)
	CENTURION_MOUNT_FAVORITES[spell] = on and true or nil;
	SetFavoriteMounts(CENTURION_MOUNT_FAVORITES); -- sorts, then sends COMPANION_UPDATE
end

-- Retail's order: a favorite that can be used here, else any mount that can;
-- where flying is allowed a flying mount goes before a ground mount.
function M.SummonRandom()
	local count = GetNumCompanions("MOUNT");
	local pools = { {}, {}, {}, {} };
	for index = 1, count do
		local _, _, spell, _, active = GetCompanionInfo("MOUNT", index);
		if active then DismissCompanion("MOUNT"); return; end
		local usable, flying = GetCompanionUsable("MOUNT", index);
		if usable then
			local rank = (M.IsFavorite(spell) and 1 or 3) + (flying and 0 or 1);
			table.insert(pools[rank], index);
		end
	end
	if IsMounted() then Dismount(); return; end
	if count == 0 then Complain("You have no mounts."); return; end
	for _, pool in ipairs(pools) do
		if #pool > 0 then
			CallCompanion("MOUNT", pool[math.random(#pool)]);
			return;
		end
	end
	-- No mount works here: casting one shows the game's own reason.
	CallCompanion("MOUNT", 1);
end

local function MacroIcon()
	for i = 1, GetNumMacroIcons() do
		local path = GetMacroIconInfo(i);
		if path and path:lower():match("([^\\]+)$") == ICON:lower() then return i; end
	end
	return 1;
end

-- An action bar holds spells, items and macros, so the button travels as a macro.
function M.PickupRandom()
	if InCombatLockdown() then Complain(ERR_NOT_IN_COMBAT); return; end
	local account, character = GetNumMacros();
	for index = 1, ACCOUNT_MACROS + character do
		if index <= account or index > ACCOUNT_MACROS then
			local _, _, body = GetMacroInfo(index);
			if body and strtrim(body) == COMMAND then PickupMacro(index); return; end
		end
	end
	if account >= ACCOUNT_MACROS and character >= CHARACTER_MACROS then
		Complain("Delete a macro first: this button needs a free macro slot.");
		return;
	end
	local own = account >= ACCOUNT_MACROS and 1 or nil;
	PickupMacro(CreateMacro("Random Mount", MacroIcon(), COMMAND, own));
	if MacroFrame and MacroFrame:IsShown() then MacroFrame_Update(); end
end

local menuFrame;
function M.ShowMenu(spell)
	local index, active = FindMount(spell);
	if not index then return; end
	menuFrame = menuFrame or CreateFrame("Frame", "CenturionMountMenu", UIParent, "UIDropDownMenuTemplate");
	local favorite = M.IsFavorite(spell);
	CloseDropDownMenus();
	EasyMenu({
		{ text = active and BINDING_NAME_DISMOUNT or MOUNT, notCheckable = true,
			disabled = not active and not GetCompanionUsable("MOUNT", index), func = function()
				local now, mounted = FindMount(spell);
				if mounted then DismissCompanion("MOUNT"); elseif now then CallCompanion("MOUNT", now); end
			end },
		{ text = favorite and "Remove Favorite" or "Set Favorite", notCheckable = true,
			func = function() M.SetFavorite(spell, not favorite); end },
		{ text = CANCEL, notCheckable = true },
	}, menuFrame, "cursor", 0, 0, "MENU");
end

function M.CreateStar(parent, size)
	local star = parent:CreateTexture(nil, "OVERLAY");
	star:SetTexture(STAR);
	star:SetWidth(size);
	star:SetHeight(size);
	star:Hide();
	return star;
end

function M.CreateRandomButton(parent, size)
	local button = CreateFrame("Button", nil, parent);
	button:SetWidth(size);
	button:SetHeight(size);
	button:EnableMouse(true);
	local icon = button:CreateTexture(nil, "ARTWORK");
	icon:SetTexture("Interface\\Icons\\"..ICON);
	icon:SetAllPoints();
	local hover = button:CreateTexture(nil, "HIGHLIGHT");
	hover:SetTexture("Interface\\Buttons\\ButtonHilight-Square");
	hover:SetBlendMode("ADD");
	hover:SetAllPoints();
	button:RegisterForDrag("LeftButton");
	button:SetScript("OnClick", M.SummonRandom);
	button:SetScript("OnDragStart", M.PickupRandom);
	button:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
		GameTooltip:SetText(TITLE, 1, 1, 1);
		GameTooltip:AddLine("Summons one of your favorite mounts at random. Without a favorite you can use here, any of your mounts.",
			1, 0.82, 0, true);
		GameTooltip:Show();
	end);
	button:SetScript("OnLeave", GameTooltip_Hide);
	button.title = TITLE;
	return button;
end

SLASH_CENTURIONRANDOMMOUNT1 = COMMAND;
SlashCmdList["CENTURIONRANDOMMOUNT"] = M.SummonRandom;

local loader = CreateFrame("Frame");
loader:RegisterEvent("VARIABLES_LOADED");
loader:SetScript("OnEvent", function()
	if type(CENTURION_MOUNT_FAVORITES) ~= "table" then CENTURION_MOUNT_FAVORITES = {}; end
	SetFavoriteMounts(CENTURION_MOUNT_FAVORITES);
end);

-- The stock Pets & Mounts grid
if CompanionButton1 then
	local pane, stars = PetPaperDollFrameCompanionFrame, {};
	local random = M.CreateRandomButton(CompanionModelFrame, 32);
	random:SetPoint("TOPRIGHT", -4, -4);

	hooksecurefunc("PetPaperDollFrame_UpdateCompanions", function()
		local mounts = pane.mode == "MOUNT";
		if mounts then random:Show(); else random:Hide(); end
		for i = 1, NUM_COMPANIONS_PER_PAGE do
			local button = _G["CompanionButton"..i];
			if not stars[i] then
				stars[i] = M.CreateStar(button, 15);
				stars[i]:SetPoint("TOPLEFT", -3, 3);
			end
			if mounts and button.creatureID and M.IsFavorite(button.spellID) then stars[i]:Show(); else stars[i]:Hide(); end
		end
	end);

	local StockClick = CompanionButton_OnClick;
	function CompanionButton_OnClick(self, button)
		if button ~= "RightButton" or pane.mode ~= "MOUNT" then return StockClick(self, button); end
		PetPaperDollFrame_UpdateCompanions(); -- the click flipped the button's selection ring
		M.ShowMenu(self.spellID);
	end
end
