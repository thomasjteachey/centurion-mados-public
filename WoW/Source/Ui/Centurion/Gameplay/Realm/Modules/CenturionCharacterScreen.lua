-- Claude ROSTER: what the character screen shows. The client reads both settings when that screen opens
-- (CharacterRoster.cpp), so a change here is seen the next time the player is there.
local page = CenturionOptions.Page("CenturionCharacterScreenOptionsPanel", "Character Screen", 35,
	"What you see while you choose a character. A change shows the next time you are at the character screen.", 2);

local TOOLTIP = "Takes effect the next time you are at the character screen.";
local place, field;

local function DropDown(section, name, cvar, default, choices, note)
	local function Get()
		local value = GetCVar(cvar);
		for _, choice in ipairs(choices) do
			if ( choice[1] == value ) then
				return value;
			end
		end
		return default;
	end
	local drop, text;
	local function Refresh()
		if ( note ) then
			for _, choice in ipairs(choices) do
				if ( choice[1] == Get() ) then
					text:SetText(choice[3]);
				end
			end
		end
		-- each only for the screen it belongs to
		for screen, other in pairs({ ["1"] = place, ["2"] = field }) do
			if ( GetCVar("characterGroup") == screen ) then
				UIDropDownMenu_EnableDropDown(other);
			else
				UIDropDownMenu_DisableDropDown(other);
			end
		end
	end
	drop = section:DropDown(name, 180, choices, Get, function(value)
		SetCVar(cvar, value);
		Refresh();
	end);
	if ( note ) then
		text = section:Note("", 2);
	end
	local load = drop.Load;
	drop.Load = function(self)
		load(self);
		Refresh();
	end;
	drop:EnableMouse(true);
	drop:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_TOPRIGHT");
		GameTooltip:SetText(TOOLTIP, nil, nil, nil, nil, 1);
	end);
	drop:SetScript("OnLeave", GameTooltip_Hide);
	return drop;
end

DropDown(CenturionOptions.Section(page, "screen", "Show"), "CenturionCharacterScreenDropDown", "characterGroup", "1", {
	{ "0", "Classic", "The selected character alone, in the homeland of its race." },
	{ "1", "Battleground", "All your characters together at a battleground flag, the selected one in front." },
	{ "2", "Battleground fight", "Your characters fight in a battleground or an arena, with others filling the teams. The one selected in the list is followed." },
}, true);

place = DropDown(CenturionOptions.Section(page, "battleground", "Battleground"), "CenturionCharacterPlaceDropDown", "characterPlace", "0", {
	{ "0", "Random" },
	{ "1", "Warsong Gulch" },
	{ "2", "Arathi Basin" },
	{ "3", "Battle for Gilneas" },
	{ "4", "Twin Peaks" },
});

field = DropDown(CenturionOptions.Section(page, "fight", "Battleground fight"), "CenturionCharacterFightDropDown", "characterFight", "0", {
	{ "0", "Random" },
	{ "1", "Arathi Basin" },
	{ "2", "Warsong Gulch" },
	{ "3", "Arenas" },
});
