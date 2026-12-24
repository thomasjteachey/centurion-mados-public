-- Third talent spec: tell the server this client can show it.
--
-- A client keeps its talent groups in a fixed array and indexes it by the group
-- count in SMSG_TALENTS_INFO. The stock client has room for two, so the server
-- sends two at most until a client asks for more. This one has three
-- (MAX_TALENT_GROUPS in TalentInfo.h; the third tab is CenturionTalentSpecs.h).
-- The server answers by sending the talents again when the character has a
-- third spec.

local MAX_TALENT_GROUPS = 3

local asked
local frame = CreateFrame("Frame")
frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:SetScript("OnEvent", function(self)
	local name = UnitName("player")
	if asked or not name or not SendAddonMessage then
		return
	end
	asked = true
	self:UnregisterEvent("PLAYER_ENTERING_WORLD")
	SendAddonMessage("CCGAMEREQ", "TALENTGROUPS:" .. MAX_TALENT_GROUPS, "WHISPER", name)
end)
