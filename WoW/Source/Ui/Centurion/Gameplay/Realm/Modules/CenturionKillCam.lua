-- CenturionKillCam.lua - the words over the kill cam (Object/ObjectClient/KillCam.cpp).
--
-- The client goes over to the killer's side half a second after the player dies: the body falls, then the last seconds are shown
-- again, unless the player switched it off (CVar killCam, on by default: Interface > Game > Centurion > Combat). Nothing
-- here may cost the dead player a choice, so the usual death popup stays up and works as it always does; this file neither
-- moves nor presses it. The picture goes on after a release and ends once the released player moves. Escape ends it too, and
-- so does anybody's offer to resurrect, so the player sees what is going on before answering.

if ( not CenturionKillCam ) then
	return;     -- a client without it
end

local frame = CreateFrame("Frame", "CenturionKillCamFrame", UIParent);
frame:SetAllPoints(UIParent);
frame:SetFrameStrata("HIGH");
frame:Hide();
tinsert(UISpecialFrames, "CenturionKillCamFrame");      -- Escape

-- In the lower part of the screen: the popups have the upper one.
local killer = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalHuge");
killer:SetPoint("BOTTOM", frame, "BOTTOM", 0, 240);

local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal");
title:SetPoint("BOTTOM", killer, "TOP", 0, 4);
title:SetText("Kill Cam");

local hint = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
hint:SetPoint("TOP", killer, "BOTTOM", 0, -6);

local function Hint()
	hint:SetText(UnitIsGhost("player") and "Move to end the kill cam" or "Release and move to end the kill cam");
end

-- However it goes away (Escape, the client's own end), the picture ends.
frame:SetScript("OnHide", function()
	CenturionKillCam("stop");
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

local watcher = CreateFrame("Frame");
watcher:Hide();
watcher:RegisterEvent("PLAYER_DEAD");
watcher:RegisterEvent("RESURRECT_REQUEST");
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

-- Only from a death until its kill cam is over or does not come. The client itself sees to a release, a step and a player
-- who is alive again.
watcher:SetScript("OnUpdate", function(self)
	local state, name, guid = CenturionKillCam("state");
	if ( state == "playing" ) then
		Hint();
		if ( not frame:IsShown() ) then
			killer:SetText(name or "");
			killer:SetTextColor(Colour(guid));
			frame:Show();
		end
	elseif ( state ~= "waiting" ) then
		frame:Hide();
		self:Hide();
	end
end);

do
	local section = CenturionOptions.Section(CenturionCombatOptionsPanel, "killCam", "Kill cam");
	section:CVarCheck("CenturionKillCamCheck", "killCam", "Show the kill cam when you die",
		"After you die, see the last few seconds from your killer's side. To end it early, release and then move.",
		function(on) if ( not on ) then frame:Hide(); end end);
end
