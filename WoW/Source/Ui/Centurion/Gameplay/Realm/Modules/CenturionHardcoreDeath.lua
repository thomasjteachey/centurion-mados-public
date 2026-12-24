-- CenturionHardcoreDeath.lua - what a Hardcore character sees when it dies.
--
-- The server says when a run is over (HARDCORE:STATE, see D:\mados-forever\protocol\legacy.md).
-- The usual release dialog then gives way to one that says so. A guild leader is first asked who
-- leads the guild from now on, because releasing the spirit disconnects the character for good.
-- No realm but Eternity sends the record, so the usual dialog stays everywhere else.

local VERB = "HARDCORE:";
local MODE_HARDCORE = 1;
local ASK_AFTER = 4;      -- seconds in the world
local CHECK_AFTER = 0.4;  -- seconds after the last key before a name is looked up

local DEATH, HANDOFF = "CENTURION_HARDCORE_DEATH", "CENTURION_HARDCORE_HANDOFF";
local state;
local handedOver;         -- the guild question is answered, or set aside

CenturionHardcore = {};
local Hardcore = CenturionHardcore;

local function Send(request)
	local name = UnitName("player");
	if ( name and SendAddonMessage ) then
		SendAddonMessage("CCGAMEREQ", VERB .. request, "WHISPER", name);
	end
end

function Hardcore.IsOver()
	return state ~= nil and state.dead and bit.band(state.modes, MODE_HARDCORE) ~= 0;
end

-- The realm answers with first names, whatever was typed.
local function FirstName(text)
	return string.lower(string.match(text or "", "%S+") or "");
end

-- ------------------------------------------------------------------ dialogs

StaticPopupDialogs[DEATH] = {
	text = "Your Hardcore run is over.\n\nThis character cannot be brought back. Releasing your spirit disconnects it.",
	button1 = "New Character",
	button2 = DEATH_RELEASE,
	OnAccept = function()
		Logout();
		return 1;   -- stays up while the client logs out
	end,
	OnCancel = function(_, _, reason)
		if ( reason == "clicked" ) then
			RepopMe();
		end
	end,
	timeout = 0,
	whileDead = 1,
	interruptCinematic = 1,
	notClosableByLogout = 1,
};

local asked, askIn, member;   -- the name last looked up, when to look, whether it is a member

StaticPopupDialogs[HANDOFF] = {
	text = "Your Hardcore run is over, and you lead your guild.\n\nWhich member leads it from now on?",
	button1 = ACCEPT,
	button2 = "Not Now",
	hasEditBox = 1,
	maxLetters = 48,
	OnShow = function(self)
		asked, askIn, member = nil, nil, nil;
		self.button1:Disable();
		self.editBox:SetText("");
		self.editBox:SetFocus();
	end,
	OnAccept = function(self)
		if ( member ) then
			Send("SETLEADER " .. self.editBox:GetText());
		end
		return 1;   -- the answer closes it
	end,
	OnCancel = function(_, _, reason)
		if ( reason == "clicked" ) then
			handedOver = true;
			Hardcore.ShowDeath();
		end
	end,
	EditBoxOnTextChanged = function(self)
		member = nil;
		self:GetParent().button1:Disable();
		askIn = FirstName(self:GetText()) ~= "" and CHECK_AFTER or nil;
	end,
	EditBoxOnEnterPressed = function(self)
		if ( member ) then
			Send("SETLEADER " .. self:GetText());
		end
	end,
	OnUpdate = function(self, elapsed)
		if ( askIn ) then
			askIn = askIn - elapsed;
			if ( askIn <= 0 ) then
				askIn = nil;
				asked = FirstName(self.editBox:GetText());
				Send("MEMBER " .. self.editBox:GetText());
			end
		end
	end,
	OnHide = function(self)
		self.editBox:SetText("");
	end,
	timeout = 0,
	whileDead = 1,
	interruptCinematic = 1,
	notClosableByLogout = 1,
};

local SETLEADER_REFUSALS = {
	[1] = "You are not in a guild.",
	[2] = "You do not lead your guild.",
	[3] = "No member of your guild has that name.",
	[4] = "That is your own name.",
	[5] = "You cannot hand your guild over now.",
};

-- Puts up the dialog that fits, in place of the usual one.
function Hardcore.ShowDeath()
	if ( not Hardcore.IsOver() or not UnitIsDead("player") ) then
		return;
	end
	StaticPopup_Hide("DEATH");
	if ( state.guildMaster and not handedOver ) then
		if ( not StaticPopup_Visible(HANDOFF) ) then
			StaticPopup_Show(HANDOFF);
		end
	elseif ( not StaticPopup_Visible(DEATH) ) then
		StaticPopup_Hide(HANDOFF);
		StaticPopup_Show(DEATH);
	end
end

hooksecurefunc("StaticPopup_Show", function(which)
	if ( which == "DEATH" and Hardcore.IsOver() ) then
		Hardcore.ShowDeath();
	end
end);

-- ------------------------------------------------------------------ the wire

function Hardcore.OnMessage(text)
	local kind, rest = string.match(text or "", "^HARDCORE:(%u+)%s*(.*)$");
	if ( kind == "STATE" ) then
		local f = {};
		for field in string.gmatch(rest, "%S+") do
			f[#f + 1] = tonumber(field) or 0;
		end
		state = { modes = f[1] or 0, dead = f[2] == 1, guildMaster = f[6] == 1 };
		Hardcore.ShowDeath();
	elseif ( kind == "MEMBER" ) then
		local name, yes = string.match(rest, "^(.-)%s*([01])$");
		local visible = StaticPopup_Visible(HANDOFF);
		local dialog = visible and _G[visible];
		-- an answer for a name that has changed since says nothing about the new one
		if ( dialog and name and not askIn and FirstName(name) == asked ) then
			member = yes == "1";
			if ( member ) then
				dialog.button1:Enable();
			end
		end
	elseif ( kind == "SETLEADER" ) then
		local code = tonumber(string.match(rest, "^%d+")) or 0;
		if ( code == 0 or code == 1 or code == 2 ) then
			handedOver = true;
			Hardcore.ShowDeath();
		end
		if ( code ~= 0 ) then
			UIErrorsFrame:AddMessage(SETLEADER_REFUSALS[code] or SETLEADER_REFUSALS[5], 1, 0.1, 0.1, 1);
		end
	end
end

local link = CreateFrame("Frame", "CenturionHardcoreLink");
local wait;
link:RegisterEvent("CHAT_MSG_ADDON");
link:RegisterEvent("PLAYER_ENTERING_WORLD");
link:RegisterEvent("PLAYER_ALIVE");
link:SetScript("OnEvent", function(self, event, prefix, text)
	if ( event == "CHAT_MSG_ADDON" ) then
		if ( prefix == "CCGAME" ) then
			Hardcore.OnMessage(text);
		end
	elseif ( event == "PLAYER_ENTERING_WORLD" ) then
		if ( not self.entered ) then
			self.entered = true;
			wait = ASK_AFTER;
		end
	else
		StaticPopup_Hide(DEATH);
		StaticPopup_Hide(HANDOFF);
	end
end);
link:SetScript("OnUpdate", function(_, elapsed)
	if ( wait ) then
		wait = wait - elapsed;
		if ( wait <= 0 ) then
			wait = nil;
			if ( not state ) then
				Send("STATE");
			end
		end
	end
end);
