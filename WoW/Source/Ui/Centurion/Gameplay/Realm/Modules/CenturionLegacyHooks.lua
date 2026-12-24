-- CenturionLegacyHooks.lua - where the rest of the interface meets the Legacy system.
--
-- The micro button and the key binding, the tracker, the achievement toast and the achievement
-- window for challenges, and the two perks the client has to know of itself: Talented (talents
-- before level 10) and Frequent Flier (flight prices). While the server has not switched the
-- system on, nothing here changes anything.

local Legacy = CenturionLegacy;
local UI = CenturionLegacyUI;

BINDING_HEADER_CENTURIONLEGACY = "Legacy";
BINDING_NAME_TOGGLELEGACYSYSTEM = "Toggle Legacy Window";

local BUTTON_TEXT = "Legacy";
local STOCK_TALENT_LEVEL = SHOW_TALENT_LEVEL;
local FLIGHT_DISCOUNT = 50;   -- percent, the server's own number

-- ------------------------------------------------------------------ micro button

local button = CreateFrame("Button", "CenturionLegacyMicroButton", MainMenuBarArtFrame, "MainMenuBarMicroButton");
button:RegisterForClicks("LeftButtonUp", "RightButtonUp");
button:SetNormalTexture(UI.MEDIA .. "MicroUp");
button:SetPushedTexture(UI.MEDIA .. "MicroDown");
button:SetDisabledTexture(UI.MEDIA .. "MicroDisabled");
button:SetHighlightTexture("Interface\\Buttons\\UI-MicroButton-Hilight");
button:SetPoint("BOTTOMLEFT", TalentMicroButton, "BOTTOMRIGHT", -3, 0);
button:Hide();

local function Label()
	button.tooltipText = MicroButtonTooltipText(BUTTON_TEXT, "TOGGLELEGACYSYSTEM");
end
Label();
button:RegisterEvent("UPDATE_BINDINGS");
button:SetScript("OnEvent", Label);
button:SetScript("OnClick", CenturionLegacy_Toggle);
button:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetText(self.tooltipText, 1, 1, 1);
	if ( Legacy.IsUnlocked() ) then
		GameTooltip:AddLine("Challenges, perks and rewards your whole account shares.", nil, nil, nil, true);
	else
		GameTooltip:AddLine("Opens with your account's first Legacy Point. Finish a Legacy challenge to earn one.", 1, 0.2, 0.2, true);
	end
	GameTooltip:Show();
end);

-- Behind the talents on the bar; in a vehicle's two rows there is only room at the end.
local function PlaceButton()
	local active = Legacy.IsActive();
	button.unused = not active;
	UI.SetShown(button, active);
	local _, beside = AchievementMicroButton:GetPoint(1);
	if ( beside ~= TalentMicroButton and beside ~= button ) then
		return;   -- Edit Mode lays the micro menu out
	end
	local parent = TalentMicroButton:GetParent();
	local vehicle = parent == VehicleMenuBarArtFrame;
	if ( parent == MainMenuBarArtFrame or vehicle ) then
		button:SetParent(parent);
	end
	button:SetScale(TalentMicroButton:GetScale());
	button:ClearAllPoints();
	button:SetPoint("BOTTOMLEFT", vehicle and HelpMicroButton or TalentMicroButton, "BOTTOMRIGHT", -3, 0);
	local want = active and not vehicle and button or TalentMicroButton;
	if ( beside ~= want ) then
		AchievementMicroButton:ClearAllPoints();
		AchievementMicroButton:SetPoint("BOTTOMLEFT", want, "BOTTOMRIGHT", -3, 0);
	end
end

hooksecurefunc("UpdateMicroButtons", function()
	if ( button.unused == nil and not Legacy.IsActive() ) then
		return;
	end
	PlaceButton();
	if ( CenturionLegacyFrame:IsShown() ) then
		button:SetButtonState("PUSHED", 1);
	elseif ( Legacy.IsUnlocked() ) then
		button:Enable();
		button:SetButtonState("NORMAL");
	else
		button:Disable();
	end
end);

-- ------------------------------------------------------------------ key binding

-- Only Eternity has the system, but the binding is built in. Every list of bindings (the Key
-- Bindings screen, the gamepad page, saved profiles) walks these two calls, so while the server
-- has not announced the system they leave out its header and its one command.
local BINDING_HEADER = "HEADER_CENTURIONLEGACY";
local BINDING_ROWS = 2;
local stockNumBindings, stockGetBinding = GetNumBindings, GetBinding;
local bindingAt;

local function HiddenBinding()
	if ( Legacy.IsActive() ) then
		return;
	end
	if ( not bindingAt or stockGetBinding(bindingAt) ~= BINDING_HEADER ) then
		bindingAt = nil;
		for i = 1, stockNumBindings() do
			if ( stockGetBinding(i) == BINDING_HEADER ) then
				bindingAt = i;
				break;
			end
		end
	end
	return bindingAt;
end

function GetNumBindings()
	return stockNumBindings() - (HiddenBinding() and BINDING_ROWS or 0);
end

function GetBinding(index, ...)
	local at = HiddenBinding();
	if ( at and type(index) == "number" and index >= at ) then
		index = index + BINDING_ROWS;
	end
	return stockGetBinding(index, ...);
end

-- ------------------------------------------------------------------ perks the client acts on

-- The client keeps the fare between characters, so every one of them starts at the full price.
UI.fare = 100;
if ( SetTaxiCostPercent ) then
	SetTaxiCostPercent(100);
end

local function ApplyPerks()
	local level = STOCK_TALENT_LEVEL - Legacy.GetPerkRank(Legacy.PERK_TALENTED);
	if ( level ~= SHOW_TALENT_LEVEL ) then
		SHOW_TALENT_LEVEL = level;
		TalentMicroButton.minLevel = level;
	end
	local fare = Legacy.GetPerkRank(Legacy.PERK_FREQUENT_FLIER) > 0 and 100 - FLIGHT_DISCOUNT or 100;
	if ( SetTaxiCostPercent and fare ~= UI.fare ) then
		UI.fare = fare;
		SetTaxiCostPercent(fare);
	end
end

Legacy.Listen(function(event)
	if ( event == "STATE" or event == "DEFS" or event == "OFF" ) then
		ApplyPerks();
		UpdateMicroButtons();
	end
end);

-- ------------------------------------------------------------------ challenges elsewhere

local function IsOurs(id)
	return Legacy.IsUnlocked() and Legacy.IsChallenge(id);
end

-- Shows a challenge, or closes the window when it is already the one on show.
local function ToggleChallenge(id)
	if ( UI.GetSelectedChallenge() == id ) then
		HideUIPanel(CenturionLegacyFrame);
	else
		UI.OpenChallenge(id);
	end
end

local stockLinkClick = WatchFrameLinkButtonTemplate_OnLeftClick;
function WatchFrameLinkButtonTemplate_OnLeftClick(self, mouse)
	if ( self.type == "ACHIEVEMENT" and not IsModifiedClick("QUESTWATCHTOGGLE") and IsOurs(self.index) ) then
		CloseDropDownMenus();
		ToggleChallenge(self.index);
		return;
	end
	return stockLinkClick(self, mouse);
end

local stockWatchOpen = WatchFrame_OpenAchievementFrame;
function WatchFrame_OpenAchievementFrame(self, id, ...)
	if ( IsOurs(id) ) then
		ToggleChallenge(id);
		return;
	end
	return stockWatchOpen(self, id, ...);
end

local stockToastClick = AchievementAlertFrame_OnClick;
function AchievementAlertFrame_OnClick(self, ...)
	if ( self.id and IsOurs(self.id) ) then
		CloseAllWindows();
		UI.OpenChallenge(self.id);
		return;
	end
	return stockToastClick(self, ...);
end

-- A challenge's toast shows its Legacy Points; the achievement itself is worth none.
hooksecurefunc("AchievementAlertFrame_ShowAlert", function(id)
	if ( not Legacy.IsChallenge(id) ) then
		return;
	end
	for i = 1, MAX_ACHIEVEMENT_ALERTS do
		local frame = _G["AchievementAlertFrame" .. i];
		if ( frame and frame.id == id and frame:IsShown() ) then
			local shield = _G["AchievementAlertFrame" .. i .. "Shield"];
			AchievementShield_SetPoints(Legacy.GetChallengePoints(id), shield.points, GameFontNormal, GameFontNormalSmall);
			shield.icon:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Shields");
		end
	end
end);

-- The achievement window leaves the challenges to ours once that can be opened.
function UI.PruneCategories(categories)
	if ( not Legacy.IsUnlocked() ) then
		return;
	end
	local ours = {};
	local function Mark(list)
		for _, category in ipairs(list) do
			ours[category.id] = true;
			Mark(category.children);
		end
	end
	Mark(Legacy.GetCategories());
	local kept = 0;
	for i = 1, #categories do
		local entry = categories[i];
		categories[i] = nil;
		if ( not ours[entry.id] ) then
			kept = kept + 1;
			categories[kept] = entry;
		end
	end
end

local function HookAchievementWindow()
	hooksecurefunc("AchievementFrameCategories_GetCategoryList", UI.PruneCategories);
	local stockSelect = AchievementFrame_SelectAchievement;
	function AchievementFrame_SelectAchievement(id, ...)
		if ( IsOurs(id) ) then
			HideUIPanel(AchievementFrame);
			UI.OpenChallenge(id);
			return;
		end
		return stockSelect(id, ...);
	end
end

if ( AchievementFrame_SelectAchievement ) then
	HookAchievementWindow();
else
	local loader = CreateFrame("Frame");
	loader:RegisterEvent("ADDON_LOADED");
	loader:SetScript("OnEvent", function(self, _, name)
		if ( name == "Blizzard_AchievementUI" ) then
			self:UnregisterAllEvents();
			HookAchievementWindow();
		end
	end);
end
