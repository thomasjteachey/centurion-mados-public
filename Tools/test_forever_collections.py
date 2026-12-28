"""Exercise the Forever side tab and its live companion list with Lua 5.1."""
from pathlib import Path

from lupa.lua51 import LuaRuntime

GAME = Path(__file__).resolve().parents[1] / "WoW/Source/Ui/Centurion/Gameplay"
PANE = GAME / "CharacterPane"

STUBS = """
local function noop() end
local methods = {}
frames = {}
function CreateFrame(kind, name, parent)
    local f = setmetatable({kind=kind, parent=parent, shown=true, value=0}, {__index=methods})
    frames[#frames+1] = f
    if name then _G[name] = f end
    return f
end
for name in ("EnableMouse EnableMouseWheel SetPoint SetAllPoints SetFrameLevel SetJustifyH SetJustifyV " ..
    "SetTexCoord SetTextColor SetStatusBarTexture SetAlpha SetCheckedTexture SetThumbTexture " ..
    "SetOrientation SetValueStep RegisterForClicks RegisterForDrag ClearModel"):gmatch("%S+") do
    methods[name] = noop
end
function methods:CreateTexture() return CreateFrame("Texture", nil, self) end
function methods:CreateFontString() return CreateFrame("Font", nil, self) end
function methods:GetFrameLevel() return 1 end
function methods:Show() self.shown = true end
function methods:Hide() self.shown = false end
function methods:IsShown() return self.shown end
function methods:IsVisible() return self.shown and (not self.parent or self.parent:IsVisible()) end
function methods:SetWidth(w) self.width = w end
function methods:SetHeight(h) self.height = h end
function methods:SetText(t) self.text = t end
function methods:SetTexture(t) self.texture = t end
function methods:SetCreature(id) self.creature = id end
function methods:SetScript(k, fn) self[k] = fn end
methods.HookScript = methods.SetScript
function methods:RegisterEvent(k) self[k] = true end
function methods:SetMinMaxValues(lo, hi) self.hi = hi end
function methods:GetMinMaxValues() return 0, self.hi end
function methods:SetValue(v) self.value = v; self:OnValueChanged() end
function methods:GetValue() return self.value end
CenturionOptionsPanel, GearManagerDialog = {}, CreateFrame("Frame")
CenturionOptions = {Section=function() return {Check=noop} end}
UIDropDownMenu_Initialize = noop
function UnitFactionGroup() return "Horde" end
function ToggleCharacter(tab) native = tab end
CENTURION_FOREVER_PANE_ENABLED = true
MOUNT, BINDING_NAME_DISMOUNT, SUMMON, PET_DISMISS = "Mount", "Dismount", "Summon", "Dismiss"
counts = {MOUNT=0, CRITTER=0}
function GetNumCompanions(kind) return counts[kind] end
function GetCompanionInfo(kind, i)
    if i <= counts[kind] then
        local id = (kind == "MOUNT" and 100 or 200) + i
        return id, nil, id+1000, "icon"..id, current == id
    end
end
function GetSpellInfo(id) return "spell"..id end
function CallCompanion(kind, i) current = GetCompanionInfo(kind, i) end
function DismissCompanion(kind) current = nil; dismissed = kind end
function PickupCompanion(kind, i) picked = GetCompanionInfo(kind, i) end
"""

CHECKS = """
-- Exercise the real tab callbacks, list rendering and detail controls without loading the paper doll.
window, preview, headerName = CreateFrame("Frame"), CreateFrame("Frame"), CreateFrame("Font")
UpdateModeWidth = function() end
CreateModeTabs()
subpanes = CenturionForeverCreateSubpanes(window, {
    Size=Size, Sprite=Sprite, Label=Label, Paint=Paint, Button=ArtButton, Show=ShowWhen, Resize=UpdateModeWidth
})
modeTabs.collections:OnClick()
assert(headerName.text == "Pets & Mounts" and not subpanes:HasDetails())
local list = CenturionForeverSubpanes
local function event(name)
    assert(list[name])
    list:OnEvent(name)
end
counts.MOUNT, counts.CRITTER = 1, 1
event("COMPANION_LEARNED")
local rows, model, action = {}
for _, f in ipairs(frames) do
    if f.OnDragStart then rows[#rows+1] = f end
    if f.kind == "PlayerModel" then model = f end
end
assert(rows[1].entry.name == "Mounts" and rows[2].label.text == "spell1101")
rows[2]:OnClick("LeftButton")
assert(subpanes:HasDetails() and model.creature == 101)
for _, f in ipairs(frames) do
    if f.kind == "Font" and f.text == "Mount" then action = f end
end
action.parent:OnClick()
event("COMPANION_UPDATE")
assert(current == 101 and action.text == "Dismount")
rows[2]:OnClick("RightButton")
assert(not current and dismissed == "MOUNT")
rows[1]:OnClick("LeftButton")
assert(not subpanes:HasDetails() and rows[3].entry.kind == "CRITTER")
rows[3]:OnDragStart()
assert(picked == 201)
rows[3]:OnClick("LeftButton")
assert(action.text == "Summon")
action.parent:OnClick()
event("COMPANION_UPDATE")
assert(current == 201 and action.text == "Dismiss")
counts.CRITTER = 0
event("COMPANION_UNLEARNED")
assert(not subpanes:HasDetails())
counts.MOUNT = 24
rows[1]:OnClick("LeftButton")
list:OnMouseWheel(-1)
rows[1]:OnDragStart()
assert(picked == 103)
ToggleCharacter("PetPaperDollFrame")
assert(native == "PetPaperDollFrame")
"""


def test_forever_collections():
    lua = LuaRuntime()
    lua.execute(STUBS)
    for path in (PANE / "ForeverCharacterArt.lua", PANE / "ForeverCharacterSubpanes.lua",
                 GAME / "Realm/Modules/CenturionGamePadRadialArt.lua"):
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))
    source = (PANE / "ExpandedCharacterPane.lua").read_text(encoding="utf-8-sig")
    lua.execute(source + "\n" + CHECKS)


if __name__ == "__main__":
    test_forever_collections()
    print("Forever Pets & Mounts checks passed")
