-- Combo-point display modes from the Centurion FrameXML.
local UNFINISHED_BUSINESS = 81500
local SCALE = 1.15
local PIP_STEP = 15          -- 12 px pip + 3 px gap, in the row's own units
-- Row centre under the health/mana bars (x 106..225 of PlayerFrame), top just
-- below the frame's lower border. Checked in a render of the client's art.
local ROW_X, ROW_Y = 165.5, -70

local owned = false
local lastPoints = 0

-- One Edit Mode anchor for the two displays. Keep it measurable even with
-- no target or zero points. The stock ComboFrame is 256 wide but its five
-- pips form a small arc around ComboPoint3, near its right edge.
local anchor = CreateFrame("Frame", "CenturionComboPointsAnchor", UIParent)
local targetPoint, targetFrame, targetRelative, targetX, targetY = ComboFrame:GetPoint(1)
-- ComboPoint3's centre relative to ComboFrame's TOPRIGHT in ComboFrame.xml.
local MID_X, MID_Y = 6, -24
ComboFrame:SetParent(anchor)
ComboFrame:SetFrameStrata("MEDIUM")
ComboFrame:ClearAllPoints()
ComboFrame:SetPoint(targetPoint, anchor, "CENTER", -MID_X, -MID_Y)

local row = CreateFrame("Frame", "CenturionPlayerComboFrame", anchor)
row:SetWidth(PIP_STEP * MAX_COMBO_POINTS - 3)
row:SetHeight(16)
row:SetPoint("CENTER")
row:Hide()

for i = 1, MAX_COMBO_POINTS do
	local pip = CreateFrame("Frame", "CenturionPlayerComboPoint" .. i, row, "ComboPointTemplate")
	pip:SetPoint("TOPLEFT", row, "TOPLEFT", (i - 1) * PIP_STEP, 0)
	_G["CenturionPlayerComboPoint" .. i .. "Highlight"]:SetAlpha(0)
	_G["CenturionPlayerComboPoint" .. i .. "Shine"]:SetAlpha(0)
end

local function KnowsUnfinishedBusiness()
	local wanted = GetSpellInfo(UNFINISHED_BUSINESS)
	if not wanted then
		return false
	end
	for tab = 1, GetNumTalentTabs() do
		for i = 1, GetNumTalents(tab) do
			local name, _, _, _, rank = GetTalentInfo(tab, i)
			if name == wanted then
				return (rank or 0) > 0
			end
		end
	end
	return false
end

-- Saved with the account's SavedVariables.lua; loaded after FrameXML is read,
-- so it is only ever looked at through Mode().
RegisterForSave("CENTURION_COMBO_POINTS")

local MODES = {
	{ value = "dynamic", text = "Dynamic" },
	{ value = "character", text = "Under your character frame" },
	{ value = "target", text = "On your target's frame" },
}

local function Mode()
	local mode = CENTURION_COMBO_POINTS
	if mode == "character" or mode == "target" then
		return mode
	end
	return "dynamic"
end

-- True while the row under the player frame shows the points (and the stock
-- target-frame pips stand down).
local function Active()
	if PlayerFrame.unit ~= "player" then
		return false
	end
	local mode = Mode()
	if mode == "character" then
		return true
	elseif mode == "target" then
		return false
	end
	return owned
end

function anchor:UpdatePosition()
	self.playerSide = Active()
	-- Preserve the player frame's scale without inheriting its visibility.
	local scale = self.playerSide and PlayerFrame:GetScale() or 1
	row:SetScale(SCALE * scale)
	self:SetSize(row:GetWidth() * row:GetScale(), row:GetHeight() * row:GetScale())
	if self.placed then return end
	self:ClearAllPoints()
	if self.playerSide then
		self:SetPoint("TOP", PlayerFrame, "TOPLEFT", ROW_X * scale, ROW_Y * scale)
	else
		self:SetPoint("CENTER", targetFrame, targetRelative, targetX + MID_X, targetY + MID_Y)
	end
end
function anchor:Home()
	self.placed = false
	self:UpdatePosition()
end
anchor:Home()
hooksecurefunc(PlayerFrame, "SetScale", function() anchor:UpdatePosition() end)

local function CurrentPoints()
	local points = GetComboPoints("player", "target")
	if points == 0 then
		points = GetComboPoints("player", "player")
	end
	return points
end

local function ClearPips()
	for i = 1, MAX_COMBO_POINTS do
		_G["CenturionPlayerComboPoint" .. i .. "Highlight"]:SetAlpha(0)
		_G["CenturionPlayerComboPoint" .. i .. "Shine"]:SetAlpha(0)
	end
end

local function UpdateRow()
	local points = Active() and CurrentPoints() or 0
	if points == 0 then
		ClearPips()
		row:Hide()
		lastPoints = 0
		return
	end

	if not row:IsShown() then
		row:Show()
		UIFrameFadeIn(row, COMBOFRAME_FADE_IN)
	end

	for i = 1, MAX_COMBO_POINTS do
		local pip = _G["CenturionPlayerComboPoint" .. i]
		local highlight = _G["CenturionPlayerComboPoint" .. i .. "Highlight"]
		local shine = _G["CenturionPlayerComboPoint" .. i .. "Shine"]
		pip:Show()
		if i <= points then
			if i > lastPoints then
				-- the stock pip animation: highlight fades in, then a shine flashes
				local fadeInfo = {}
				fadeInfo.mode = "IN"
				fadeInfo.timeToFade = COMBOFRAME_HIGHLIGHT_FADE_IN
				fadeInfo.finishedFunc = ComboPointShineFadeIn
				fadeInfo.finishedArg1 = shine
				UIFrameFade(highlight, fadeInfo)
			end
		else
			if ENABLE_COLORBLIND_MODE == "1" then
				pip:Hide()
			end
			highlight:SetAlpha(0)
			shine:SetAlpha(0)
		end
	end
	lastPoints = points
end

-- The stock target-frame pips stand down while the row is in charge.
local StockComboFrameUpdate = ComboFrame_Update
function ComboFrame_Update()
	if anchor.playerSide ~= Active() then
		anchor:UpdatePosition()
		if CenturionEditModeOverlays and CenturionEditModeOverlays:IsShown() then
			EditMode_RefreshOverlays()
		end
	end
	if Active() then
		ComboPoint1Highlight:SetAlpha(0)
		ComboPoint1Shine:SetAlpha(0)
		ComboFrame:Hide()
		COMBO_FRAME_LAST_NUM_POINTS = 0
	else
		StockComboFrameUpdate()
	end
	UpdateRow()
end

row:RegisterEvent("VARIABLES_LOADED")
row:RegisterEvent("PLAYER_ENTERING_WORLD")
row:RegisterEvent("PLAYER_TALENT_UPDATE")
row:RegisterEvent("ACTIVE_TALENT_GROUP_CHANGED")
row:RegisterEvent("CHARACTER_POINTS_CHANGED")
row:RegisterEvent("SPELLS_CHANGED")
row:RegisterEvent("UNIT_COMBO_POINTS")
row:RegisterEvent("PLAYER_TARGET_CHANGED")
row:RegisterEvent("UNIT_ENTERED_VEHICLE")
row:RegisterEvent("UNIT_EXITED_VEHICLE")
row:SetScript("OnEvent", function(self, event, unit)
	if (event == "UNIT_COMBO_POINTS" or event == "UNIT_ENTERED_VEHICLE" or event == "UNIT_EXITED_VEHICLE")
		and unit ~= "player" then
		return
	end
	if event ~= "UNIT_COMBO_POINTS" and event ~= "PLAYER_TARGET_CHANGED" then
		owned = KnowsUnfinishedBusiness()
	end
	ComboFrame_Update()
end)

-- The Centurion page registers before this module is loaded.
local panel = CenturionUnitFrameOptionsPanel
if panel then
	local header = panel:CreateFontString(nil, "ARTWORK", "GameFontNormal")
	header:SetPoint("TOPLEFT", panel.title, "BOTTOMLEFT", 0, -16)
	header:SetText("Combo points")

	local dropDown = CreateFrame("Frame", "CenturionComboPointsDropDown", panel, "UIDropDownMenuTemplate")
	dropDown:SetPoint("TOPLEFT", header, "BOTTOMLEFT", -16, -4)
	UIDropDownMenu_SetWidth(dropDown, 200)

	local hint = panel:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
	hint:SetPoint("TOPLEFT", dropDown, "BOTTOMLEFT", 18, -2)
	hint:SetPoint("RIGHT", panel, "RIGHT", -32, 0)
	hint:SetJustifyH("LEFT")
	hint:SetJustifyV("TOP")
	hint:SetHeight(24) -- a FontString only wraps when it has a height

	local function ModeText(value)
		for _, m in ipairs(MODES) do
			if m.value == value then
				return m.text
			end
		end
		return MODES[1].text
	end

	local function Refresh()
		local mode = Mode()
		UIDropDownMenu_SetSelectedValue(dropDown, mode)
		UIDropDownMenu_SetText(dropDown, ModeText(mode))
		if mode == "dynamic" then
			hint:SetText("Under your character frame while you have Unfinished Business, on your target's frame otherwise.")
		elseif mode == "character" then
			hint:SetText("Always in a row under your character frame.")
		else
			hint:SetText("Always on your target's frame, the standard place.")
		end
	end

	local function OnSelect(button)
		CENTURION_COMBO_POINTS = button.value
		Refresh()
		ComboFrame_Update()
	end

	UIDropDownMenu_Initialize(dropDown, function()
		for _, m in ipairs(MODES) do
			local info = UIDropDownMenu_CreateInfo()
			info.text = m.text
			info.value = m.value
			info.func = OnSelect
			info.checked = (Mode() == m.value)
			UIDropDownMenu_AddButton(info)
		end
	end)

	panel:HookScript("OnShow", Refresh)
	Refresh()
end

