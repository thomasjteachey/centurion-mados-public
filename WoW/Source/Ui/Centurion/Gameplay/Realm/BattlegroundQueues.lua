-- CENTURION: Battlegrounds-tab toggles. Both stay hidden until the server
-- answers, so a realm (or a server build) without them keeps the stock tab.
--   CCGAMEREQ TQUEUE[:0|1]    -> CCGAME TQUEUE:<on>:<locked>            tournament queue
--                             -> CCGAME TQUEUEWHY:<why>:<level>:<rules> why it reads so,
--                                                                       and what a match does
--   CCGAMEREQ GURUCHEST[:0|1] -> CCGAME GURUCHEST:<on>                  Gurubashi hourly chest
--
-- TQUEUEWHY arrives on a line of its own so that a client built before it
-- existed still matches the TQUEUE line whole; one that never hears it shows
-- the tournament queue without the explanation rather than not at all.

-- Tournament::QueueLockReason
local TQUEUE_WHY_FREE = 0;
local TQUEUE_WHY_BELOW_LEVEL = 2;
local TQUEUE_WHY_BUSY = 4;
-- Tournament::QueueRuleFlags
local TQUEUE_RULE_LOADOUT = 1;
local TQUEUE_RULE_BAN_CONSUMABLES = 2;

CENTURION_TOURNAMENT_QUEUE_TITLE = "Tournament queue";
-- No line for a tournament character and none for a sixty: the header below
-- already says every match is a tournament match, and saying it twice was the
-- verbose half of this tooltip. What is left only ever shows with the forcing
-- rule off (FREE, BUSY) or to somebody not there yet (BELOW_LEVEL).
CENTURION_TOURNAMENT_QUEUE_WHY = {
	[TQUEUE_WHY_FREE] = "Yours to set, while you are out of every queue and match.",
	[TQUEUE_WHY_BELOW_LEVEL] = "World characters join the tournament at level %d. Until then your battlegrounds are ordinary ones.",
	[TQUEUE_WHY_BUSY] = "Leave every queue and match to change this.",
};
CENTURION_TOURNAMENT_QUEUE_RULES_HEADER = "At level %d, all matches are considered tournament matches, and the following apply:";
-- The bullet is U+2022: FRIZQT__.TTF, which is what a tooltip is drawn in, has
-- the glyph (checked in the client's own locale-enUS.MPQ copy), so it renders
-- rather than boxing.
CENTURION_TOURNAMENT_QUEUE_RULE_GEAR = "• Outlawed gear, underleveled gear, and empty slots are replaced with tournament starter gear.";
CENTURION_TOURNAMENT_QUEUE_RULE_CRUNCH = "• Epic equipment above item level 72 and epic weapons above 67 are crunched down.";
CENTURION_TOURNAMENT_QUEUE_RULE_BACK = "• Your own gear is returned when the battleground or arena ends.";
-- Not gated on the loadout: the armour lock and the talent rule hold in a
-- tournament match whether or not the gear swap is switched on.
CENTURION_TOURNAMENT_QUEUE_RULE_EQUIP = "• You cannot change out or unequip any equipment besides weapons, trinkets, and shields.";
CENTURION_TOURNAMENT_QUEUE_RULE_FOOD = "• Your food, water, bandages, ammunition, and spell reagents aren't consumed on use.";
CENTURION_TOURNAMENT_QUEUE_RULE_BAGS = "• Nothing else from your bags works - only the special PvP consumables.";
CENTURION_TOURNAMENT_QUEUE_RULE_TALENTS = "• Changing talents is strictly forbidden.";
CENTURION_GURUBASHI_CHEST_TOOLTIP = "Gurubashi chest\n\nWhen the hourly Gurubashi Arena chest appears, everyone in Stranglethorn Vale is pulled into the Battle Ring to fight for it.\n\nUncheck to stay where you are and not count towards the chest.";

local CenturionPVPToggles = { gurubashiChestAnswered = false, queueMinLevel = 60 };

local function CenturionPVPToggles_Send(message)
	local playerName = UnitName("player");
	if ( SendAddonMessage and playerName ) then
		SendAddonMessage("CCGAMEREQ", message, "WHISPER", playerName);
	end
end

local function CenturionPVPToggles_Query()
	CenturionPVPToggles_Send("TQUEUE");
	CenturionPVPToggles_Send("GURUCHEST");
end

local function CenturionPVPToggles_SetLabelEnabled(button, enabled)
	local text = _G[button:GetName().."Text"];
	if ( not text ) then
		return;
	end
	if ( enabled ) then
		text:SetTextColor(NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b);
	else
		text:SetTextColor(GRAY_FONT_COLOR.r, GRAY_FONT_COLOR.g, GRAY_FONT_COLOR.b);
	end
end

local function CenturionPVPToggles_SetChecked(button, checked)
	if ( checked ) then
		button:SetChecked(1);
	else
		button:SetChecked(nil);
	end
end

-- Locked is this box's ordinary state - a tournament character never leaves the
-- tournament queue and neither does anybody at the tournament level - so being
-- read is most of what it is for. A disabled button hears no mouse unless it is
-- told to, hence the flag: the box greys out, stops taking clicks, and still
-- answers the cursor with the whole deal.
local function CenturionTournamentQueue_OnLoad(self)
	if ( self.SetMotionScriptsWhileDisabled ) then
		self:SetMotionScriptsWhileDisabled(true);
		self.centurionCanDisable = true;
	end
	-- Without that call the box is left live and merely dressed as locked (grey
	-- label, clicks put back in OnClick), because a box that cannot be read is
	-- worse than one that looks clickable.
end

local function CenturionPVPToggles_HasRule(rules, rule)
	return rules and math.floor(rules / rule) % 2 == 1;
end

local function CenturionTournamentQueue_OnEnter(self)
	GameTooltip:SetOwner(self, "ANCHOR_BOTTOMRIGHT", 5, 40);
	GameTooltip:SetText(CENTURION_TOURNAMENT_QUEUE_TITLE, 1, 1, 1);

	local why = CenturionPVPToggles.queueWhy;
	local whyText = why and CENTURION_TOURNAMENT_QUEUE_WHY[why];
	if ( whyText ) then
		if ( why == TQUEUE_WHY_BELOW_LEVEL ) then
			whyText = format(whyText, CenturionPVPToggles.queueMinLevel);
		end
		GameTooltip:AddLine(" ");
		GameTooltip:AddLine(whyText, HIGHLIGHT_FONT_COLOR.r, HIGHLIGHT_FONT_COLOR.g, HIGHLIGHT_FONT_COLOR.b, 1);
	end

	-- Only the rules this realm is actually running: the server says which.
	local rules = CenturionPVPToggles.queueRules;
	if ( rules ) then
		GameTooltip:AddLine(" ");
		GameTooltip:AddLine(format(CENTURION_TOURNAMENT_QUEUE_RULES_HEADER, CenturionPVPToggles.queueMinLevel),
			HIGHLIGHT_FONT_COLOR.r, HIGHLIGHT_FONT_COLOR.g, HIGHLIGHT_FONT_COLOR.b, 1);
		if ( CenturionPVPToggles_HasRule(rules, TQUEUE_RULE_LOADOUT) ) then
			GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_GEAR, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
			GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_CRUNCH, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
			GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_BACK, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
		end
		GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_EQUIP, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
		GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_FOOD, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
		if ( CenturionPVPToggles_HasRule(rules, TQUEUE_RULE_BAN_CONSUMABLES) ) then
			GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_BAGS, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
		end
		GameTooltip:AddLine(CENTURION_TOURNAMENT_QUEUE_RULE_TALENTS, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
	end

	GameTooltip:Show();
end

local function CenturionTournamentQueue_OnClick(self)
	-- Belt and braces for a client that lets a disabled box be clicked anyway:
	-- put it back where the server left it and say nothing.
	if ( CenturionPVPToggles.queueLocked ) then
		CenturionPVPToggles_SetChecked(self, CenturionPVPToggles.queueOn);
		return;
	end

	if ( self:GetChecked() ) then
		CenturionPVPToggles_Send("TQUEUE:1");
	else
		CenturionPVPToggles_Send("TQUEUE:0");
	end
end

local function CenturionGurubashiChest_OnClick(self)
	if ( self:GetChecked() ) then
		CenturionPVPToggles_Send("GURUCHEST:1");
	else
		CenturionPVPToggles_Send("GURUCHEST:0");
	end
end

local function CenturionPVPToggles_OnEvent(self, event, prefix, message)
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		CenturionPVPToggles_Query();
		return;
	end
	if ( prefix ~= "CCGAME" or type(message) ~= "string" ) then
		return;
	end

	local on, locked = string.match(message, "^TQUEUE:(%d):(%d)$");
	if ( on ) then
		local button = PVPBattlegroundFrameTournamentQueue;
		CenturionPVPToggles.queueOn = (on == "1");
		CenturionPVPToggles.queueLocked = (locked == "1");
		CenturionPVPToggles_SetChecked(button, CenturionPVPToggles.queueOn);
		if ( CenturionPVPToggles.queueLocked and button.centurionCanDisable ) then
			button:Disable();
		else
			button:Enable();
		end
		CenturionPVPToggles_SetLabelEnabled(button, not CenturionPVPToggles.queueLocked);
		button:Show();
		return;
	end

	local why, minLevel, rules = string.match(message, "^TQUEUEWHY:(%d+):(%d+):(%d+)$");
	if ( why ) then
		CenturionPVPToggles.queueWhy = tonumber(why);
		CenturionPVPToggles.queueMinLevel = tonumber(minLevel);
		CenturionPVPToggles.queueRules = tonumber(rules);
		-- Redraw whatever the cursor is already sitting on.
		if ( GameTooltip:IsOwned(PVPBattlegroundFrameTournamentQueue) ) then
			CenturionTournamentQueue_OnEnter(PVPBattlegroundFrameTournamentQueue);
		end
		return;
	end

	on = string.match(message, "^GURUCHEST:(%d)$");
	if ( on ) then
		CenturionPVPToggles.gurubashiChestAnswered = true;
		CenturionPVPToggles_SetChecked(PVPBattlegroundFrameGurubashiChest, on == "1");
		PVPBattlegroundFrameGurubashiChest:Show();
		WintergraspTimer:Hide();
	end
end

local CenturionPVPTogglesFrame = CreateFrame("Frame");
CenturionPVPTogglesFrame:RegisterEvent("PLAYER_ENTERING_WORLD");
CenturionPVPTogglesFrame:RegisterEvent("CHAT_MSG_ADDON");
CenturionPVPTogglesFrame:SetScript("OnEvent", CenturionPVPToggles_OnEvent);
-- END CENTURION toggles


local function CreateQueueToggle(name, y, label, onClick, onEnter)
    local parent = PVPBattlegroundFrame
    local button = CreateFrame("CheckButton", name, parent)
    button:SetWidth(22)
    button:SetHeight(22)
    button:SetPoint("RIGHT", parent, "TOPRIGHT", -40, y)
    button:SetHitRectInsets(-110, 0, 0, 0)
    button:SetNormalTexture("Interface\\Buttons\\UI-CheckBox-Up")
    button:SetPushedTexture("Interface\\Buttons\\UI-CheckBox-Down")
    button:SetHighlightTexture("Interface\\Buttons\\UI-CheckBox-Highlight", "ADD")
    button:SetCheckedTexture("Interface\\Buttons\\UI-CheckBox-Check")
    button:SetDisabledCheckedTexture("Interface\\Buttons\\UI-CheckBox-Check-Disabled")

    local text = button:CreateFontString(name .. "Text", "ARTWORK", "GameFontNormalSmall")
    text:SetJustifyH("RIGHT")
    text:SetText(label)
    text:SetPoint("RIGHT", button, "LEFT", -1, 1)

    button:SetScript("OnClick", onClick)
    button:SetScript("OnEnter", onEnter)
    button:SetScript("OnLeave", GameTooltip_Hide)
    button:Hide()
    return button
end

CreateQueueToggle("PVPBattlegroundFrameGurubashiChest", -47, "Gurubashi chest",
    CenturionGurubashiChest_OnClick, function(self)
        GameTooltip:SetOwner(self, "ANCHOR_BOTTOMRIGHT", 5, 40)
        GameTooltip:SetText(CENTURION_GURUBASHI_CHEST_TOOLTIP, nil, nil, nil, nil, 1)
    end)
local tournament = CreateQueueToggle("PVPBattlegroundFrameTournamentQueue", -65, CENTURION_TOURNAMENT_QUEUE_TITLE,
    CenturionTournamentQueue_OnClick, CenturionTournamentQueue_OnEnter)
CenturionTournamentQueue_OnLoad(tournament)

PVPBattlegroundFrame:HookScript("OnShow", function()
    if CenturionPVPToggles.gurubashiChestAnswered then
        WintergraspTimer:Hide()
    end
    CenturionPVPToggles_Query()
end)
