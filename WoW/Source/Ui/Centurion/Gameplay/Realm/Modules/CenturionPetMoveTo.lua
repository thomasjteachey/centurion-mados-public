-- The pet Move To order. The order itself is client code (PetInfo.cpp):
-- pressing it puts a reticle on the ground and the click sends the pet there.
-- This file names it for the pet bar, adds /petmoveto and names the two key
-- bindings in Bindings.xml. Stay left the pet bar when Move To took its slot,
-- so it gets a binding too; /petstay still works.

PET_ACTION_MOVE_TO = "Move To";
PET_MOVE_TO_TEXTURE = "Interface\\Icons\\Ability_Hunter_GoForTheThroat";

BINDING_HEADER_CENTURIONPET = "Pet Orders";
BINDING_NAME_CENTURIONPET_MOVETO = "Pet Move To";
BINDING_NAME_CENTURIONPET_STAY = "Pet Stay";

SLASH_PET_MOVE_TO1 = "/petmoveto";
SlashCmdList["PET_MOVE_TO"] = function()
	PetMoveTo();
end
