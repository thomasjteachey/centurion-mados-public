#pragma once

namespace CenturionClient {

// The third talent spec in the talent window. Runs at the end of
// Blizzard_TalentUI.lua's own chunk (FrameScript_SetFileAppendix), which is how
// it reaches that file's locals: specs, specTabs, numSpecTabs and
// talentSpecInfoCache. The stock file stays as it is.
inline constexpr char TalentSpecsAppendix[] = R"lua(
TALENT_SPEC_TERTIARY = TALENT_SPEC_TERTIARY or "Tertiary Talents";
TALENT_SPEC_TERTIARY_GLYPH = TALENT_SPEC_TERTIARY_GLYPH or "Tertiary Glyphs";

specs["spec3"] = {
	name = TALENT_SPEC_TERTIARY,
	talentGroup = 3,
	unit = "player",
	pet = false,
	tooltip = TALENT_SPEC_TERTIARY,
	portraitUnit = "player",
	defaultSpecTexture = "Interface\\Icons\\Ability_Marksmanship",
	hasGlyphs = true,
	glyphName = TALENT_SPEC_TERTIARY_GLYPH,
};
talentSpecInfoCache["spec3"] = { };

TALENT_SORT_ORDER = { "spec1", "spec2", "spec3", "petspec1" };
-- Activate Tertiary Spec, what SetActiveTalentGroup(3) casts.
TALENT_ACTIVATION_SPELLS[3] = 63656;

-- The window's third tab is the pet's. It becomes the third spec's, and the
-- pet gets a fourth below it, so the tabs read spec 1, 2, 3, pet.
local CenturionStockTalentFrameOnLoad = PlayerTalentFrame_OnLoad;
function PlayerTalentFrame_OnLoad(self)
	local petTab = CreateFrame("CheckButton", "PlayerSpecTab4", self, "PlayerSpecTabTemplate");
	petTab:SetID(4);
	PlayerSpecTab_Load(PlayerSpecTab3, "spec3");
	PlayerSpecTab_Load(petTab, "petspec1");
	-- PlayerSpecTab_Load counts every call, and the third tab has had two.
	numSpecTabs = 4;
	CenturionStockTalentFrameOnLoad(self);
end
)lua";

}
