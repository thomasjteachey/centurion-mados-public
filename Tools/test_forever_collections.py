"""Exercise Forever character tabs and the live companion list with Lua 5.1."""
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
for name in ("EnableMouse EnableMouseWheel SetAllPoints SetFrameLevel SetJustifyH SetJustifyV " ..
    "SetTextColor SetStatusBarTexture SetAlpha SetCheckedTexture SetThumbTexture " ..
    "SetOrientation SetValueStep RegisterForClicks RegisterForDrag ClearModel"):gmatch("%S+") do
    methods[name] = noop
end
function methods:CreateTexture(_, layer)
    local t = CreateFrame("Texture", nil, self)
    t.layer = layer
    return t
end
function methods:SetPoint(...) self.point = {...} end
function methods:SetTexCoord(...) self.uv = {...} end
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


def run_pane_checks(checks):
    lua = LuaRuntime()
    lua.execute(STUBS)
    for path in (PANE / "ForeverCharacterArt.lua", PANE / "ForeverCharacterSubpanes.lua",
                 GAME / "Realm/Modules/CenturionGamePadRadialArt.lua"):
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))
    source = (PANE / "ExpandedCharacterPane.lua").read_text(encoding="utf-8-sig")
    lua.execute(source + "\n" + checks)


def test_forever_collections():
    run_pane_checks(CHECKS)


def test_forever_tab_hover():
    run_pane_checks("""
window, preview, headerName = CreateFrame("Frame"), CreateFrame("Frame"), CreateFrame("Font")
subpanes = {Select=function() end}
UpdateModeWidth, CreateStats, CreateTitleManager = function() end, function() end, function() end
function UnitPVPName() return "Player" end
function UnitExists() return true end
GameTooltip = CreateFrame("Tooltip")
function GameTooltip:SetOwner(owner, anchor, x, y)
    self.owner, self.anchor, self.x, self.y = owner, anchor, x, y
end
function GameTooltip_Hide() GameTooltip:Hide() end
local function layer(button, name)
    for _, t in ipairs(frames) do
        if t.parent == button and t.layer == name then return t end
    end
end
CreateModeTabs()
for i, key in ipairs({"character","reputation","skills","pvp","currency","statistics","collections"}) do
    local button = modeTabs[key]
    assert(button.height == 55 and button.point[3] == -(i-1)*57)
    local base, hover = layer(button, "BACKGROUND"), layer(button, "HIGHLIGHT")
    local icon, selected = layer(button, "ARTWORK"), layer(button, "OVERLAY")
    assert(base.uv[1] == ART.SideTab[2]/1024 and hover.uv[1] == ART.SideHover[2]/1024)
    assert(selected.uv[1] == ART.SideSelected[2]/1024 and selected.shown == (key == "character"))
    -- Check the clipped interior at double resolution, including the beveled corners.
    local widths = {}
    for _, part in ipairs(button.iconParts) do
        assert(part.layer == "ARTWORK" and part.point[4] == 2)
        local first = 60 - 2 * part.point[5]
        for y = first, first + 2 * part.height - 1 do
            assert(not widths[y])
            widths[y] = 2 * part.width
        end
    end
    for y = 0, 119 do
        local edge = math.min(y, 119-y)
        assert(widths[y] == (edge >= 16 and math.min(89, 59 + edge) or nil))
    end
    local normal, highlight, u = base.uv, hover.uv, icon.uv[1]
    button:OnEnter()
    assert(GameTooltip.shown and GameTooltip.owner == button and GameTooltip.text == modeNames[key])
    assert(GameTooltip.anchor == "ANCHOR_RIGHT" and GameTooltip.x == -4 and GameTooltip.y == -4)
    assert(selected.shown == (key == "character") and base.uv == normal)
    button:OnMouseDown("LeftButton")
    assert(icon.uv[1] < u)
    button:OnMouseUp("LeftButton")
    button:OnClick()
    assert(icon.uv[1] == u and selected.shown and hover.uv == highlight and base.uv == normal)
    button:OnLeave()
    assert(not GameTooltip.shown and selected.shown and base.uv == normal)
    button:OnEnter()
    button:OnMouseDown("LeftButton")
    button:OnLeave()
    button:OnHide()
    assert(icon.uv[1] == u and selected.shown and not GameTooltip.shown)
    for name in pairs(modeNames) do
        assert(modeTabs[name].selected.shown == (key == name))
    end
end
CreateSidebar()
function UnitClass() return "Druid", "DRUID" end
function UnitLevel() return 60 end
function UnitRace() return nil end
function SetPortraitTexture(icon, unit) icon.portrait = unit end
RAID_CLASS_COLORS = {DRUID={r=1,g=1,b=1}}
headerPortrait = CreateFrame("Texture")
levelText.SetFormattedText = function() end
RefreshHeader()
for _, part in ipairs(modeTabs.character.iconParts) do assert(part.portrait == "player") end
for _, key in ipairs(SIDEBAR_TABS) do
    view = key
    UpdateSidebarTabs()
    local button = statTabs[key]
    button:OnEnter()
    assert(GameTooltip.shown and GameTooltip.owner == button and GameTooltip.x == 0)
    assert(button.selected.shown and not layer(button, "HIGHLIGHT"))
    assert(button.art.uv[1] == ART.StatsTab[2]/1024)
    button:OnLeave()
    assert(not GameTooltip.shown and button.selected.shown)
end
""")


if __name__ == "__main__":
    test_forever_collections()
    test_forever_tab_hover()
    print("Forever tab hover and Pets & Mounts checks passed")
