-- Centurion double capstones: a tree's capstone row (tier 7, the 31-point row)
-- may hold two talents, and only one of them can be learned; the server refuses
-- the second (Player::GetHeldExclusiveCapstone). Capstones that share one cell
-- are drawn as ONE slot, so the prerequisite arrow runs straight down into it,
-- with a small switch under the slot that picks which capstone it shows. The
-- slot shows the capstone holding a point, else the switch's pick. While
-- previewing, picking the other capstone on the switch moves the point over.
local CENTURION_CAPSTONE_TIER = 7;
local centurionCapstonePick = {};	-- [tab..":"..column] = talent index picked on the switch
local centurionCapstoneUpdating;	-- the talent frame TalentFrame_Update is drawing
local centurionCapstoneHidden;		-- talent indexes that frame must not draw arrows for

-- The capstones of a tab, by talent index: { index, column, name, icon, rank, held }.
-- held counts preview points while previewing.
local function TalentFrame_GetCapstones(frame, tab)
	local list = {};
	if ( not frame or frame.pet or not tab ) then
		return list;
	end
	local preview = GetCVarBool("previewTalents") and not frame.inspect;
	for i = 1, GetNumTalents(tab, frame.inspect, frame.pet) do
		local name, icon, tier, column, rank, _, _, _, previewRank = GetTalentInfo(tab, i, frame.inspect, frame.pet, frame.talentGroup);
		if ( name and tier == CENTURION_CAPSTONE_TIER ) then
			rank = rank or 0;
			list[#list + 1] = { index = i, column = column, name = name, icon = icon, rank = rank, held = (preview and previewRank) or rank };
		end
	end
	return list;
end

-- The capstones in one cell, and the one its slot shows.
local function TalentFrame_GetCapstoneCell(caps, tab, column)
	local cell, shown = {}, nil;
	for _, cap in ipairs(caps) do
		if ( cap.column == column ) then
			cell[#cell + 1] = cap;
			if ( cap.held > 0 and not shown ) then
				shown = cap;
			end
		end
	end
	if ( not shown ) then
		local pick = centurionCapstonePick[tab..":"..column];
		for _, cap in ipairs(cell) do
			if ( cap.index == pick ) then
				shown = cap;
			end
		end
	end
	return cell, shown or cell[1];
end

-- Talent indexes of the capstones a slot does not show.
local function TalentFrame_GetHiddenCapstones(frame, tab)
	local hidden = {};
	local caps = TalentFrame_GetCapstones(frame, tab);
	for _, cap in ipairs(caps) do
		local _, shown = TalentFrame_GetCapstoneCell(caps, tab, cap.column);
		if ( shown ~= cap ) then
			hidden[cap.index] = true;
		end
	end
	return hidden;
end

-- TalentFrame_Update draws every talent's arrows; a capstone the slot does not
-- show draws none, so only the shown one's arrow reaches the slot.
local Centurion_GetTalentPrereqs = GetTalentPrereqs;
function GetTalentPrereqs(tab, index, ...)
	local frame = centurionCapstoneUpdating;
	if ( frame ) then
		if ( not centurionCapstoneHidden ) then
			centurionCapstoneHidden = TalentFrame_GetHiddenCapstones(frame, tab);
		end
		if ( centurionCapstoneHidden[index] ) then
			return;
		end
	end
	return Centurion_GetTalentPrereqs(tab, index, ...);
end

-- For the talent at index on PlayerTalentFrame: the other capstone of the tab
-- already taken (or nil), and its partner capstones (empty when it has none).
local function PlayerTalentFrame_GetCapstoneChoice(tab, index)
	local partners, taken, isCapstone = {}, nil, false;
	local caps = TalentFrame_GetCapstones(PlayerTalentFrame, tab);
	for _, cap in ipairs(caps) do
		if ( cap.index == index ) then
			isCapstone = true;
		end
	end
	if ( not isCapstone ) then
		return nil, partners;
	end
	for _, cap in ipairs(caps) do
		if ( cap.index ~= index ) then
			partners[#partners + 1] = cap;
			if ( cap.held > 0 and not taken ) then
				taken = cap;
			end
		end
	end
	return taken, partners;
end

local function PlayerTalentFrame_AddCapstoneTooltip(button)
	local tab = PanelTemplates_GetSelectedTab(PlayerTalentFrame);
	local _, partners = PlayerTalentFrame_GetCapstoneChoice(tab, button:GetID());
	if ( #partners == 0 ) then
		return;
	end
	GameTooltip:AddLine("Capstone Choice", 0.25, 0.88, 0.82);
	GameTooltip:Show();
end

-- Switch buttons: click picks the capstone the slot shows; while previewing it
-- moves a preview point over; a learned capstone stays until a talent reset.
local function CanMovePreviewCapstone(frame, tab, held, index)
    if ( frame.inspect or held.rank > 0 or not GetCVarBool("previewTalents") ) then
        return false;
    end
    local _, _, _, _, _, _, _, _, _, meetsPreviewPrereq = GetTalentInfo(tab, index, frame.inspect, frame.pet, frame.talentGroup);
    return meetsPreviewPrereq;
end

local function MovePreviewCapstone(frame, tab, held, index)
    AddPreviewTalentPoints(tab, held.index, -held.held, frame.pet, frame.talentGroup);
    AddPreviewTalentPoints(tab, index, 1, frame.pet, frame.talentGroup);
end

local function TalentFrame_CapstoneSwitch_OnClick(self)
	local frame = self.frame;
	local caps = TalentFrame_GetCapstones(frame, self.tab);
	local _, shown = TalentFrame_GetCapstoneCell(caps, self.tab, self.column);
	if ( not shown or shown.index == self.index ) then
		return;
	end
	if ( shown.held > 0 ) then
		if ( not CanMovePreviewCapstone(frame, self.tab, shown, self.index) ) then
			return;
		end
		MovePreviewCapstone(frame, self.tab, shown, self.index);
	end
	centurionCapstonePick[self.tab..":"..self.column] = self.index;
	TalentFrame_Update(frame);
end

local function TalentFrame_CapstoneSwitch_OnEnter(self)
	local frame = self.frame;
	local preview = GetCVarBool("previewTalents");
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetTalent(self.tab, self.index, frame.inspect, frame.pet, frame.talentGroup, preview);
	local caps = TalentFrame_GetCapstones(frame, self.tab);
	local _, shown = TalentFrame_GetCapstoneCell(caps, self.tab, self.column);
	local text;
	if ( not shown or shown.index == self.index ) then
		text = nil;
	elseif ( frame.inspect ) then
		text = "Click to show this capstone.";
	elseif ( shown.held > 0 and (shown.rank > 0 or not preview) ) then
		text = "You have "..shown.name.."; reset your talents to switch.";
	elseif ( shown.held > 0 ) then
		text = "Click to move your point here.";
	else
		text = "Click to show this capstone.";
	end
	if ( text ) then
		GameTooltip:AddLine(text, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
	end
	GameTooltip:Show();
end

local function TalentFrame_GetCapstoneSwitch(frame, n, parent)
	frame.centurionCapstoneSwitches = frame.centurionCapstoneSwitches or {};
	local switch = frame.centurionCapstoneSwitches[n];
	if ( not switch ) then
		switch = CreateFrame("Frame", nil, parent);
		switch:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
			tile = true, tileSize = 8, edgeSize = 8, insets = { left = 2, right = 2, top = 2, bottom = 2 } });
		switch:SetBackdropColor(0, 0, 0, 0.9);
		switch:SetBackdropBorderColor(0.36, 0.29, 0.17);
		switch.buttons = {};
		frame.centurionCapstoneSwitches[n] = switch;
	end
	switch:SetParent(parent);
	return switch;
end

local function TalentFrame_GetCapstoneSwitchButton(switch, k)
	local button = switch.buttons[k];
	if ( not button ) then
		button = CreateFrame("Button", nil, switch);
		button:SetWidth(18);
		button:SetHeight(18);
		button.edge = button:CreateTexture(nil, "BACKGROUND");
		button.edge:SetAllPoints(button);
		button.icon = button:CreateTexture(nil, "ARTWORK");
		button.icon:SetPoint("TOPLEFT", button, "TOPLEFT", 1, -1);
		button.icon:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -1, 1);
		button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
		button:SetScript("OnClick", TalentFrame_CapstoneSwitch_OnClick);
		button:SetScript("OnEnter", TalentFrame_CapstoneSwitch_OnEnter);
		button:SetScript("OnLeave", GameTooltip_Hide);
		switch.buttons[k] = button;
	end
	return button;
end

-- After TalentFrame_Update: each shared cell shows one capstone with a switch
-- under it; a capstone not taken while another one of the tab is gets dimmed.
local function TalentFrame_UpdateCapstones(TalentFrame)
	local used = 0;
	if ( not TalentFrame.pet ) then
		local tab = PanelTemplates_GetSelectedTab(TalentFrame);
		local frameName = TalentFrame:GetName().."Talent";
		local caps = TalentFrame_GetCapstones(TalentFrame, tab);
		local takenAny = false;
		for _, cap in ipairs(caps) do
			if ( cap.held > 0 ) then
				takenAny = true;
			end
		end
		local done = {};
		for _, cap in ipairs(caps) do
			if ( not done[cap.column] ) then
				done[cap.column] = true;
				local cell, shown = TalentFrame_GetCapstoneCell(caps, tab, cap.column);
				local buttonName = frameName..shown.index;
				local button = _G[buttonName];
				for _, other in ipairs(cell) do
					if ( other ~= shown and _G[frameName..other.index] ) then
						_G[frameName..other.index]:Hide();
					end
				end
				if ( button and button:IsShown() ) then
					if ( takenAny and shown.held == 0 ) then
						SetItemButtonDesaturated(button, 1, 0.65, 0.65, 0.65);
						_G[buttonName.."Slot"]:SetVertexColor(0.5, 0.5, 0.5);
						_G[buttonName.."RankBorder"]:Hide();
						_G[buttonName.."Rank"]:Hide();
					end
					if ( #cell > 1 ) then
						used = used + 1;
						local switch = TalentFrame_GetCapstoneSwitch(TalentFrame, used, button:GetParent());
						switch:SetWidth(6 + #cell * 18 + (#cell - 1) * 3);
						switch:SetHeight(24);
						switch:ClearAllPoints();
						switch:SetPoint("TOP", button, "BOTTOM", 0, -4);
						switch:SetFrameLevel(button:GetFrameLevel() + 2);
						for k, member in ipairs(cell) do
							local mini = TalentFrame_GetCapstoneSwitchButton(switch, k);
							mini.frame, mini.tab, mini.column, mini.index = TalentFrame, tab, member.column, member.index;
							mini:ClearAllPoints();
							mini:SetPoint("LEFT", switch, "LEFT", 3 + (k - 1) * 21, 0);
							mini.icon:SetTexture(member.icon);
							if ( member == shown ) then
								mini.edge:SetTexture(1, 0.82, 0);
								mini.icon:SetDesaturated(nil);
								mini.icon:SetVertexColor(1, 1, 1);
							else
								mini.edge:SetTexture(0.2, 0.2, 0.2);
								mini.icon:SetDesaturated(1);
								mini.icon:SetVertexColor(0.55, 0.55, 0.55);
							end
							mini:Show();
						end
						for k = #cell + 1, #switch.buttons do
							switch.buttons[k]:Hide();
						end
						switch:Show();
					end
				end
			end
		end
	end
	local switches = TalentFrame.centurionCapstoneSwitches;
	if ( switches ) then
		for n = used + 1, #switches do
			switches[n]:Hide();
		end
	end
end

local Centurion_TalentFrame_Update = TalentFrame_Update;
function TalentFrame_Update(TalentFrame)
	centurionCapstoneUpdating, centurionCapstoneHidden = TalentFrame, nil;
	Centurion_TalentFrame_Update(TalentFrame);
	centurionCapstoneUpdating, centurionCapstoneHidden = nil, nil;
	if ( TalentFrame ) then
		TalentFrame_UpdateCapstones(TalentFrame);
	end
end

-- TalentFrameBase is shared by the player and inspect panes. The player's
-- talent buttons get their stock scripts when Blizzard_TalentUI loads.
local function InstallPlayerTalentRules()
    local frame = PlayerTalentFrame
    frame:UnregisterEvent("PREVIEW_PET_TALENT_POINTS_CHANGED")
    frame:UnregisterEvent("PET_TALENT_UPDATE")

    local updateSpecTab = PlayerSpecTab_Update
    function PlayerSpecTab_Update(tab, activeGroup, numGroups, activePetGroup)
        return updateSpecTab(tab, activeGroup, numGroups, activePetGroup, 0)
    end

    local toggleTalents, openTalents = PlayerTalentFrame_Toggle, PlayerTalentFrame_Open
    function PlayerTalentFrame_Toggle(pet, ...)
        if not pet then
            return toggleTalents(pet, ...)
        end
    end
    function PlayerTalentFrame_Open(pet, ...)
        if not pet then
            return openTalents(pet, ...)
        end
    end

    local function hideGlyphs() end
    PlayerTalentFrame_ToggleGlyphFrame = hideGlyphs
    PlayerTalentFrame_OpenGlyphFrame = hideGlyphs
    PlayerTalentFrame_ShowGlyphFrame = hideGlyphs

    for index = 1, MAX_NUM_TALENTS do
        local button = _G["PlayerTalentFrameTalent" .. index]
        if button then
            local click = button:GetScript("OnClick")
            button:SetScript("OnClick", function(self, mouseButton, ...)
                if mouseButton == "LeftButton" and not IsModifiedClick("CHATLINK")
                    and frame.talentGroup == GetActiveTalentGroup(false, false) then
                    local tab = PanelTemplates_GetSelectedTab(frame)
                    local taken = PlayerTalentFrame_GetCapstoneChoice(tab, self:GetID())
                    if taken then
                        if CanMovePreviewCapstone(frame, tab, taken, self:GetID()) then
                            MovePreviewCapstone(frame, tab, taken, self:GetID())
                        end
                        return
                    end
                end
                return click(self, mouseButton, ...)
            end)
            button:HookScript("OnEnter", PlayerTalentFrame_AddCapstoneTooltip)
            button:HookScript("OnEvent", function(self)
                if GameTooltip:IsOwned(self) then
                    PlayerTalentFrame_AddCapstoneTooltip(self)
                end
            end)
        end
    end
end

if IsAddOnLoaded("Blizzard_TalentUI") then
    InstallPlayerTalentRules()
else
    local loader = CreateFrame("Frame")
    loader:RegisterEvent("ADDON_LOADED")
    loader:SetScript("OnEvent", function(self, _, name)
        if name == "Blizzard_TalentUI" then
            self:UnregisterEvent("ADDON_LOADED")
            InstallPlayerTalentRules()
        end
    end)
end
