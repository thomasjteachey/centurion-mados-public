-- Centurion: Violet Hold (map 1608, "The Violet Hold Gauntlet") dies like an arena -
-- the death popup offers Spectator Mode and the dead see no ghost screen - but it is
-- a battleground in the client's Map.dbc, as it is on the server. For a while it was
-- an arena there (InstanceType 4), which is what the client decides those two things
-- from, and the client then held the Hold to its own arena rules too: it refused
-- every potion and Rebirth before the server ever heard of them. So the map is a
-- battleground again and the two are done by hand: the death popup below, and the
-- server's Spectator Mode aura (92335) for the ghost screen.
--
-- Found by name, the one thing that tells it from the other battlegrounds here. An
-- arena map that is queued with no team size is the same place under its old row,
-- kept so the rules below still hold if the row ever goes back.
local CENTURION_LAST_STAND_MAP = "The Violet Hold Gauntlet";
local function CenturionIsLastStandBattlefield()
	local name, instanceType = GetInstanceInfo();
	if ( instanceType == "pvp" ) then
		return name == CENTURION_LAST_STAND_MAP;
	end
	if ( instanceType ~= "arena" ) then
		return false;
	end
	for i = 1, (MAX_BATTLEFIELD_QUEUES or 2) do
		local status, _, _, _, _, teamSize = GetBattlefieldStatus(i);
		if ( status == "active" ) then
			return teamSize == 0;
		end
	end
	return false;
end

-- The death popup there, as it reads in an arena: "Release spirit to enter
-- Spectator Mode", and the spectator line in chat on release. Stock StaticPopup.lua
-- decides both on IsActiveBattlefieldArena() alone. The line names the battleground
-- icon and Leave Battleground, which is what the minimap offers in the Hold now.
CENTURION_LAST_STAND_SPECTATOR = "You are in Spectator Mode. To abandon this battle, right click the battleground icon on the minimap and select 'Leave Battleground'.";
do
	local death = StaticPopupDialogs and StaticPopupDialogs["DEATH"];
	if ( death ) then
		local onShow, onAccept = death.OnShow, death.OnAccept;
		death.OnShow = function(self, ...)
			onShow(self, ...);
			if ( CenturionIsLastStandBattlefield() and not IsActiveBattlefieldArena() ) then
				self.text:SetText(DEATH_RELEASE_SPECTATOR);
			end
		end
		death.OnAccept = function(self, ...)
			if ( CenturionIsLastStandBattlefield() and not IsActiveBattlefieldArena() ) then
				local info = ChatTypeInfo["SYSTEM"];
				DEFAULT_CHAT_FRAME:AddMessage(CENTURION_LAST_STAND_SPECTATOR, info.r, info.g, info.b, info.id);
			end
			return onAccept(self, ...);
		end
	end
end

-- No corpse prompt there, as in an arena. The Hold has no graveyard, so a released
-- ghost stands on its own corpse and the client puts up "You can resurrect in 30 sec",
-- then "Resurrect now?" - a button the server refuses, because the dead there come
-- back when the wave falls (BattlegroundVHR::AllowsCorpseReclaim). The client skips
-- that prompt only in an arena, so it is refused here. UIParent's CORPSE_IN_RANGE
-- handler looks StaticPopup_Show up when it runs, so wrapping the global reaches it.
do
	local show = StaticPopup_Show;
	if ( show ) then
		StaticPopup_Show = function(which, ...)
			if ( which == "RECOVER_CORPSE" and CenturionIsLastStandBattlefield() ) then
				return nil;
			end
			return show(which, ...);
		end
	end
end

-- The scoreboard stays a battleground one there: it opens mid-match and keeps
-- the battleground columns.
local function CenturionScoreboard_IsArena()
	if ( CenturionIsLastStandBattlefield() ) then
		return nil, nil;
	end
	return IsActiveBattlefieldArena();
end

-- The client also slots every player of the other side into arena1-5, which in
-- the Hold means the clones. A run sends far more than five and the slots are
-- never given back mid-match, so the enemy frames would show the first five
-- clones and then go stale. Keep them hidden there.
--
-- Blizzard_ArenaUI loads on demand, so its visibility rule is wrapped once it
-- has. Wrapped rather than hooked afterwards: showing the frames and hiding them
-- again re-lays-out the quest tracker each time.
local CenturionLastStandFrame = CreateFrame("Frame");
CenturionLastStandFrame:RegisterEvent("ADDON_LOADED");
-- The status that tells the Hold from an arena arrives after the loading
-- screen, so whatever was decided at PLAYER_ENTERING_WORLD is decided again.
CenturionLastStandFrame:RegisterEvent("UPDATE_BATTLEFIELD_STATUS");
CenturionLastStandFrame:RegisterEvent("PLAYER_REGEN_ENABLED");
CenturionLastStandFrame:SetScript("OnEvent", function(self, event, arg1)
	if ( event == "ADDON_LOADED" ) then
		if ( arg1 ~= "Blizzard_ArenaUI" ) then
			return;
		end
		local updateVisible = ArenaEnemyFrames_UpdateVisible;
		ArenaEnemyFrames_UpdateVisible = function()
			if ( CenturionIsLastStandBattlefield() ) then
				ArenaEnemyFrames:Hide();
			else
				updateVisible();
			end
		end
	end
	-- Out of combat only: the enemy frames are secure. A status that lands in
	-- combat is picked up when it ends.
	if ( ArenaEnemyFrames_UpdateVisible and not InCombatLockdown() ) then
		ArenaEnemyFrames_UpdateVisible();
	end
end);

-- Keep the stock scoreboard layout and derive battleground teams from the
-- signed honor field sent by Centurion. The stock faction comes from race.
WORLDSTATECOREFRAME_BUTTON_TEXT_OFFSET = -28
local drawScoreboard = WorldStateScoreFrame_Update
function WorldStateScoreFrame_Update(...)
    if CenturionScoreboard_IsArena() then
        return drawScoreboard(...)
    end

    local getScore = GetBattlefieldScore
    local isArena = IsActiveBattlefieldArena
    IsActiveBattlefieldArena = CenturionIsLastStandBattlefield() and function() return nil, nil end or isArena
    GetBattlefieldScore = function(index)
        local name, kb, hk, deaths, honor, faction, rank, race, class, classToken, damage, healing = getScore(index)
        if name and honor then
            faction = honor > 0 and 0 or 1
        end
        return name, kb, hk, deaths, honor, faction, rank, race, class, classToken, damage, healing
    end
    local ok, err = pcall(drawScoreboard, ...)
    GetBattlefieldScore = getScore
    IsActiveBattlefieldArena = isArena
    if not ok then
        error(err, 0)
    end

    WorldStateScoreFrameTab2:Hide()
    WorldStateScoreFrameTab3:Hide()
    WorldStateScoreFrameHonorGainedText:SetText("Team")
    WorldStateScoreFrameHonorGained.tooltip = "Team"

    local offset = FauxScrollFrame_GetOffset(WorldStateScoreScrollFrame)
    local rows = math.min(MAX_WORLDSTATE_SCORE_BUTTONS, GetNumBattlefieldScores() - offset)
    for row = 1, rows do
        local name, _, _, _, honor = getScore(offset + row)
        local label = name and honor and (honor > 0 and "H" or "A") or ""
        _G["WorldStateScoreButton" .. row .. "HonorGained"]:SetText(label)
    end
end

local toggleScoreboard = ToggleWorldStateScoreFrame
function ToggleWorldStateScoreFrame()
    if not CenturionIsLastStandBattlefield() or not IsActiveBattlefieldArena() then
        return toggleScoreboard()
    end
    if WorldStateScoreFrame:IsShown() then
        HideUIPanel(WorldStateScoreFrame)
    elseif MiniMapBattlefieldFrame.status == "active" then
        ShowUIPanel(WorldStateScoreFrame)
    end
end
