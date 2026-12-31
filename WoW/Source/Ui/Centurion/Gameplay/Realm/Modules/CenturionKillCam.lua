-- CenturionKillCam.lua - the words and the button over the kill cam (Object/ObjectClient/KillCam.cpp).
--
-- The client goes over to the killer's side half a second after the player dies: the body falls, then the last seconds are shown
-- again, unless the player switched it off (CVar killCam, on by default: Interface > Game > Centurion > Combat). Nothing
-- here may cost the dead player a choice: Release Spirit is on screen the whole time, moving or Escape ends it too, and so
-- does anybody's offer to resurrect, so the player sees what is going on before answering.

if ( not CenturionKillCam ) then
	return;     -- a client without it
end

local DEATH_DIALOG = "DEATH";
local RAISED = { "RESURRECT", "RESURRECT_NO_SICKNESS", "RESURRECT_NO_TIMER" };

local frame = CreateFrame("Frame", "CenturionKillCamFrame", UIParent);
frame:SetAllPoints(UIParent);
frame:SetFrameStrata("HIGH");
frame:Hide();
tinsert(UISpecialFrames, "CenturionKillCamFrame");      -- Escape

local killer = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalHuge");

local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal");
title:SetPoint("BOTTOM", killer, "TOP", 0, 4);
title:SetText("Kill Cam");

local release = CreateFrame("Button", "CenturionKillCamRelease", frame, "UIPanelButtonTemplate");
release:SetText(DEATH_RELEASE or "Release Spirit");

-- A soulstone, or Reincarnation: the death popup's second button.
local rise = CreateFrame("Button", "CenturionKillCamRise", frame, "UIPanelButtonTemplate");
rise:Hide();

local hint = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
hint:SetText("Move to end the kill cam");

-- Every button lies exactly where the death popup has its own, wherever that popup is just now: nobody has to look for
-- it. The words go around them. Without a popup there is no button, and the words are where it would be.
local function Over(button, theirs)
	local scale = theirs:GetEffectiveScale() / frame:GetEffectiveScale();
	button:SetWidth(theirs:GetWidth() * scale);
	button:SetHeight(theirs:GetHeight() * scale);
	button:ClearAllPoints();
	button:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", theirs:GetLeft() * scale, theirs:GetBottom() * scale);
end

local function Place(popup)
	local first = popup and _G[popup:GetName() .. "Button1"];
	killer:ClearAllPoints();
	hint:ClearAllPoints();
	if ( not (first and first:GetLeft() and popup:GetCenter()) ) then
		killer:SetPoint("TOP", frame, "TOP", 0, -135);
		hint:SetPoint("TOP", killer, "BOTTOM", 0, -40);
		return;
	end
	Over(release, first);
	local second = _G[popup:GetName() .. "Button2"];
	if ( second and second:IsShown() and second:GetLeft() ) then
		Over(rise, second);
	else
		rise:ClearAllPoints();
		rise:SetPoint("LEFT", release, "RIGHT", 13, 0);
	end
	local scale = first:GetEffectiveScale() / frame:GetEffectiveScale();
	local middle = popup:GetCenter() * popup:GetEffectiveScale() / frame:GetEffectiveScale();
	killer:SetPoint("BOTTOM", frame, "BOTTOMLEFT", middle, first:GetTop() * scale + 16);
	hint:SetPoint("TOP", frame, "BOTTOMLEFT", middle, first:GetBottom() * scale - 6);
end

local popupPutAway;     -- the usual death popup was up and is ours to bring back

local function Raised()
	for _, which in ipairs(RAISED) do
		if ( StaticPopup_Visible(which) ) then
			return true;
		end
	end
end

-- The usual popup again, with its own rules for what its buttons do in this place.
local function DeathPopup()
	if ( not popupPutAway ) then
		return;
	end
	if ( UnitIsDead("player") and not UnitIsGhost("player") and not Raised() and not StaticPopup_Visible(DEATH_DIALOG)
			and not StaticPopup_Show(DEATH_DIALOG) ) then
		return;     -- no room for it on the screen (four popups are up): the watcher asks again
	end
	popupPutAway = nil;
end

-- As the usual popup: nobody is released out of the air, or the corpse stays up there.
local function Falling()
	return IsFalling() and not IsOutOfBounds();
end

local grey;
local function Buttons(falling)
	if ( falling ~= grey ) then
		grey = falling;
		if ( falling ) then
			release:Disable();
			rise:Disable();
		else
			release:Enable();
			rise:Enable();
		end
	end
end

local function Press(which)
	if ( Falling() ) then
		return;
	end
	frame:Hide();
	local popup = StaticPopup_Visible(DEATH_DIALOG);
	popup = popup and _G[popup];
	if ( popup ) then
		StaticPopup_OnClick(popup, which);
	end
end

release:SetScript("OnClick", function() PlaySound("igMainMenuOptionCheckBoxOn"); Press(1); end);
rise:SetScript("OnClick", function() PlaySound("igMainMenuOptionCheckBoxOn"); Press(2); end);

-- However it goes away (a button, Escape, the client's own end), the picture ends and the popup is back.
frame:SetScript("OnHide", function()
	CenturionKillCam("stop");
	DeathPopup();
end);

local function Colour(guid)
	local class;
	if ( guid and GetPlayerInfoByGUID ) then
		class = select(2, GetPlayerInfoByGUID(guid));
	end
	local colour = class and RAID_CLASS_COLORS and RAID_CLASS_COLORS[class];
	if ( colour ) then
		return colour.r, colour.g, colour.b;
	end
	return 1, 1, 1;
end

local function Begin(name, guid)
	popupPutAway = nil;
	local popup = StaticPopup_Visible(DEATH_DIALOG);
	popup = popup and _G[popup];
	Place(popup);       -- before it goes: it has no place once it is hidden
	if ( popup ) then
		local soulstone = HasSoulstone and HasSoulstone();
		StaticPopup_Hide(DEATH_DIALOG);
		popupPutAway = true;
		release:Show();
		if ( soulstone ) then
			rise:SetText(soulstone);
			rise:Show();
		else
			rise:Hide();
		end
	else
		-- No popup, no release here (yet).
		release:Hide();
		rise:Hide();
	end
	killer:SetText(name or "");
	killer:SetTextColor(Colour(guid));
	frame:Show();
end

local watcher = CreateFrame("Frame");
watcher:Hide();
watcher:RegisterEvent("PLAYER_DEAD");
watcher:RegisterEvent("RESURRECT_REQUEST");
watcher:RegisterEvent("PLAYER_ALIVE");
watcher:RegisterEvent("PLAYER_UNGHOST");
watcher:RegisterEvent("PLAYER_LEAVING_WORLD");

watcher:SetScript("OnEvent", function(self, event)
	if ( event == "PLAYER_DEAD" ) then
		if ( CenturionHardcore and CenturionHardcore.IsOver and CenturionHardcore.IsOver() ) then
			CenturionKillCam("stop");       -- that death has its own questions
		else
			self:Show();
		end
		return;
	end
	CenturionKillCam("stop");
	frame:Hide();
	self:Hide();
end);

-- Only from a death until its kill cam is over (and the usual popup back), or does not come.
watcher:SetScript("OnUpdate", function(self)
	local state, name, guid = CenturionKillCam("state");
	if ( state == "playing" ) then
		if ( not frame:IsShown() ) then
			Begin(name, guid);
		elseif ( StaticPopup_Visible(DEATH_DIALOG) ) then
			if ( popupPutAway ) then
				StaticPopup_Hide(DEATH_DIALOG);     -- the game put it up again
			else
				Begin(name, guid);      -- it came after the picture had begun: now there is a release to offer
			end
		end
		Buttons(Falling() and true or false);
	elseif ( state ~= "waiting" ) then
		frame:Hide();
		DeathPopup();
		if ( not popupPutAway ) then
			self:Hide();
		end
	end
end);

do
	local section = CenturionOptions.Section(CenturionCombatOptionsPanel, "killCam", "Kill cam");
	section:CVarCheck("CenturionKillCamCheck", "killCam", "Show the kill cam when you die",
		"After you die, see the last few seconds from your killer's side. You can release at any moment, and moving ends it.",
		function(on) if ( not on ) then frame:Hide(); end end);
end
