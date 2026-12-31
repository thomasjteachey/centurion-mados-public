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
    "SetOrientation SetValueStep RegisterForClicks RegisterForDrag ClearModel SetBlendMode"):gmatch("%S+") do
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
local function visibility(frame, shown)
    local was = frame:IsVisible()
    frame.shown = shown
    if was == frame:IsVisible() then return end
    local function notify(parent)
        local callback = parent[shown and "OnShow" or "OnHide"]
        if callback then callback(parent) end
        for _, child in ipairs(frames) do
            if child.parent == parent and child.shown then notify(child) end
        end
    end
    notify(frame)
end
function methods:Show() visibility(self, true) end
function methods:Hide() visibility(self, false) end
function methods:IsShown() return self.shown end
function methods:IsVisible() return self.shown and (not self.parent or self.parent:IsVisible()) end
function methods:SetWidth(w) self.width = w end
function methods:SetHeight(h) self.height = h end
function methods:SetText(t) self.text = t end
function methods:SetTexture(t) self.texture = t end
function methods:SetCreature(id, display) self.creature, self.display = id, display end
function methods:GetModel() if hasPet and not dead then return "Pet.m2" end end
function methods:SetRotation(angle) self.rotation = angle end
function CursorHasItem() return false end
function GetCursorPosition() return cursor, 0 end
function IsMouseButtonDown(button) return held and button == "LeftButton" end
function methods:SetScript(k, fn) self[k] = fn end
methods.HookScript = methods.SetScript
function methods:RegisterEvent(k) self[k] = true end
function methods:UnregisterAllEvents()
    for k in pairs(self) do if k:match("^[A-Z_]+$") then self[k] = nil end end
end
function fire(event, ...)
    for _, f in ipairs(frames) do
        if f[event] and f.OnEvent then f:OnEvent(event, ...) end
    end
end
function UnitIsDead(unit) return unit == "pet" and dead end
function UnitName() return "Hunter" end
requests = 0
function SendAddonMessage(prefix, verb, channel, who)
    assert(prefix == "CCGAMEREQ" and verb == "BEASTRIDER" and channel == "WHISPER" and who == "Hunter")
    requests = requests + 1
end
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
SlashCmdList, CANCEL = {}, "Cancel"
function CloseDropDownMenus() menu = nil end
function EasyMenu(items) menu = items end
unusable, flyers = {}, {}
function GetCompanionUsable(kind, i)
    local id = GetCompanionInfo(kind, i)
    return not unusable[id] and 1 or nil, flyers[id] and 1 or nil
end
function SetFavoriteMounts(list) favorites = list; fire("COMPANION_UPDATE") end
function IsMounted() return riding end
function Dismount() riding = nil end
UIErrorsFrame = {AddMessage=function(_, text) complaint = text end}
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
-- A right-click opens retail's menu: mount or dismount, favorite, cancel.
assert(not rows[2].star.shown)
rows[2]:OnClick("RightButton")
assert(current == 101 and #menu == 3 and menu[1].text == "Dismount" and menu[2].text == "Set Favorite")
menu[2].func()
assert(CENTURION_MOUNT_FAVORITES[1101] and favorites[1101] and rows[2].star.shown)
rows[2]:OnClick("RightButton")
assert(menu[2].text == "Remove Favorite")
menu[2].func()
assert(not next(favorites) and not rows[2].star.shown)
unusable[101] = true
rows[2]:OnClick("RightButton")
assert(not menu[1].disabled)
menu[1].func()
assert(not current and dismissed == "MOUNT")
rows[2]:OnClick("RightButton")
assert(menu[1].text == "Mount" and menu[1].disabled)
unusable = {}
local random
for _, f in ipairs(frames) do if f.title then random = f end end
assert(random.shown)
random:OnClick()
assert(current == 101)
random:OnClick()
assert(not current)
subpanes:Select("character")
assert(not random.shown)
subpanes:Select("collections")
event("COMPANION_UPDATE")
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


def run_pane_checks(checks, setup=""):
    lua = LuaRuntime()
    lua.execute(STUBS)
    lua.execute(setup)
    for path in (PANE / "ForeverCharacterArt.lua", PANE / "ForeverCharacterSubpanes.lua",
                 GAME / "Realm/Modules/CenturionGamePadRadialArt.lua",
                 GAME / "Realm/Modules/CenturionMountFavorites.lua"):
        lua.execute(path.read_text(encoding="utf-8-sig"), name="@" + str(path))
    source = (PANE / "ExpandedCharacterPane.lua").read_text(encoding="utf-8-sig")
    lua.execute(source + "\n" + checks)


def test_forever_collections():
    run_pane_checks(CHECKS)


def test_random_mount():
    run_pane_checks("""
local M = CenturionMounts
local function picks()
    local seen, count = {}, 0
    for _ = 1, 300 do
        current = nil
        M.SummonRandom()
        if not seen[current] then seen[current] = true; count = count + 1 end
    end
    current = nil
    return seen, count
end
M.SummonRandom()
assert(complaint == "You have no mounts." and not current)
counts.MOUNT = 5
local seen, count = picks()
assert(count == 5)
M.SetFavorite(1102, true)
M.SetFavorite(1104, true)
seen, count = picks()
assert(count == 2 and seen[102] and seen[104])
flyers = {[104]=true, [105]=true}
seen, count = picks()
assert(count == 1 and seen[104])
unusable = {[104]=true}
seen, count = picks()
assert(count == 1 and seen[102])
unusable = {[102]=true, [104]=true}
seen, count = picks()
assert(count == 1 and seen[105])
-- Nothing works here: one is still tried, for the game's own message.
unusable = {true, [101]=true, [102]=true, [103]=true, [104]=true, [105]=true}
M.SummonRandom()
assert(current == 101)
current, riding = nil, true
M.SummonRandom()
assert(not riding and not current)
SlashCmdList.CENTURIONRANDOMMOUNT("")
assert(current == 101)
-- The saved table replaces the default one after this file has run.
CENTURION_MOUNT_FAVORITES = {[1103]=true}
fire("VARIABLES_LOADED")
assert(favorites[1103] and M.IsFavorite(1103) and not M.IsFavorite(1102))

-- Dragging: one macro, made once, in the first free kind.
local macros, own, cursorMacro = {}, {}
function InCombatLockdown() return fighting end
ERR_NOT_IN_COMBAT = "combat"
function strtrim(s) return s:match("^%s*(.-)%s*$") end
function GetNumMacros() return #macros, #own end
function GetMacroInfo(i) local m = i > 36 and own[i-36] or macros[i]; if m then return m.name, m.icon, m.body end end
function GetNumMacroIcons() return 3 end
function GetMacroIconInfo(i) return ({"Interface\\\\Icons\\\\A", "Interface\\\\Icons\\\\Ability_Mount_RidingHorse", "B"})[i] end
function CreateMacro(name, icon, body, mine)
    local list = mine and own or macros
    list[#list+1] = {name=name, icon=icon, body=body}
    return #list + (mine and 36 or 0)
end
function PickupMacro(i) cursorMacro = i end
fighting = true
M.PickupRandom()
assert(not cursorMacro and complaint == "combat")
fighting = nil
for _ = 1, 2 do
    M.PickupRandom()
    assert(cursorMacro == 1 and #macros == 1 and macros[1].icon == 2 and macros[1].body == "/randommount")
end
for i = 1, 36 do macros[i] = {name="x", body="/dance"} end
M.PickupRandom()
assert(cursorMacro == 37 and #own == 1)
M.PickupRandom()
assert(cursorMacro == 37 and #own == 1)
for i = 1, 18 do own[i] = {name="x", body="/dance"} end
cursorMacro = nil
M.PickupRandom()
assert(not cursorMacro and complaint:find("free macro slot"))
""")


def test_stock_grid_favorites():
    run_pane_checks("""
PetPaperDollFrame_UpdateCompanions()
local function star(i)
    for _, f in ipairs(frames) do
        if f.kind == "Texture" and f.parent == _G["CompanionButton"..i] then return f.shown end
    end
end
local random
for _, f in ipairs(frames) do if f.title then random = f end end
assert(random.parent == CompanionModelFrame and random.shown and not star(1))
CompanionButton_OnClick(CompanionButton2, "RightButton")
assert(stockClicks == 0 and menu[2].text == "Set Favorite")
menu[2].func()
PetPaperDollFrame_UpdateCompanions()
assert(star(2) and not star(1) and not star(3))
CompanionButton_OnClick(CompanionButton2, "LeftButton")
assert(stockClicks == 1)
PetPaperDollFrameCompanionFrame.mode = "CRITTER"
PetPaperDollFrame_UpdateCompanions()
assert(not random.shown and not star(2))
CompanionButton_OnClick(CompanionButton2, "RightButton")
assert(stockClicks == 2)
""", """
CENTURION_FOREVER_PANE_ENABLED = false
CompanionModelFrame = CreateFrame("DressUpModel")
PetPaperDollFrameCompanionFrame = {mode="MOUNT"}
counts.MOUNT, NUM_COMPANIONS_PER_PAGE, stockClicks = 2, 3, 0
for i = 1, 3 do CreateFrame("CheckButton", "CompanionButton"..i) end
function PetPaperDollFrame_UpdateCompanions()
    for i = 1, 3 do
        local b = _G["CompanionButton"..i]
        local creature, _, spell = GetCompanionInfo(PetPaperDollFrameCompanionFrame.mode, i)
        b.creatureID, b.spellID = creature, spell
    end
end
function CompanionButton_OnClick() stockClicks = stockClicks + 1 end
function hooksecurefunc(name, callback)
    local original = _G[name] or function() end
    _G[name] = function(...) original(...) callback(...) end
end
""")


def test_saved_bars_keep_their_mount():
    """ClassBoot profiles name a mount by its place in the list, which favorites change."""
    source = (GAME / "Realm/Modules/CENTURION_ClassBoot.lua").read_text(encoding="utf-8-sig")
    start = source.index("local function companionSpell")
    lua = LuaRuntime()
    lua.execute("""
list = {{"Zebra", 3}, {"Bear", 1}, {"Cat", 2}}  -- Zebra is a favorite
function GetNumCompanions() return #list end
function GetCompanionInfo(_, i) if list[i] then return i, list[i][1], list[i][2] end end
function ClearCursor() end
function PickupCompanion(_, i) held = list[i][2] end
function cursorKind() return held end
function PlaceAction() placed, held = held, nil end
function GetActionInfo() return "companion" end
""" + source[start:source.index("\nend", source.index("local function placeCompanion"))] + """
end
assert(companionSpell("MOUNT", 1) == 3 and not companionSpell("MOUNT", 0) and not companionSpell("UNKNOWN", 1))
assert(placeCompanion(1, "MOUNT", 3, 3) and placed == 3)   -- by spell
assert(placeCompanion(1, "MOUNT", 3) and placed == 3)      -- an old profile: third by name
assert(placeCompanion(1, "MOUNT", 1) and placed == 1)
assert(not placeCompanion(1, "MOUNT", 9) and not placeCompanion(1, "MOUNT", 1, 77))
""")


def test_unit_mount_previews():
    run_pane_checks("""
window, preview, headerName = CreateFrame("Frame"), CreateFrame("Frame"), CreateFrame("Font")
UpdateModeWidth = function() end
CreateModeTabs()
subpanes = CenturionForeverCreateSubpanes(window, {
    Size=Size, Sprite=Sprite, Label=Label, Paint=Paint, Button=ArtButton, Show=ShowWhen, Resize=UpdateModeWidth
})
counts.MOUNT = 3
local mounts = {{-89799, "Beast Rider", 89799}, {-89153, "Plainsrunning", 89153}, {14560, "Swift White Steed", 23228}}
function GetCompanionInfo(kind, i) return unpack(mounts[i]) end
modeTabs.collections:OnClick()
local rows, model = {}
for _, f in ipairs(frames) do
    if f.OnDragStart then rows[#rows+1] = f end
    if f.kind == "PlayerModel" then model = f end
end
assert(rows[2].label.text == "Beast Rider" and rows[3].label.text == "Plainsrunning")
rows[2]:OnClick("LeftButton")
assert(model.creature == -89799 and requests == 1)
fire("CHAT_MSG_ADDON", "CCGAME", "BEASTRIDER:12345")
assert(model.display == 12345)
cursor, held = 30, true
model:OnMouseDown("LeftButton")
cursor = 120
model:OnUpdate()
assert(model.rotation == 1)
held = false
model:OnUpdate()
assert(not model.OnUpdate)
fire("COMPANION_UPDATE")
assert(model.display == 12345 and model.rotation == 1 and requests == 1)
hasPet = true
fire("UNIT_PET", "player")
fire("CHAT_MSG_ADDON", "CCGAME", "BEASTRIDER:888")
assert(model.creature == -89799 and not model.display)
dead = true
fire("UNIT_HEALTH", "pet")
dead = nil
fire("UNIT_HEALTH", "pet")
assert(requests == 1)
rows[3]:OnClick("LeftButton")
assert(model.creature == -89153 and model.rotation == 0)
rows[4]:OnClick("LeftButton")
held = true
model:OnMouseDown("LeftButton")
assert(model.OnUpdate)
model:OnMouseUp("LeftButton")
assert(not model.OnUpdate)
hasPet = nil
fire("UNIT_PET", "player")
fire("CHAT_MSG_ADDON", "CCGAME", "BEASTRIDER:777")
assert(model.creature == 14560 and not model.display and requests == 1)
""")


def test_stock_mount_previews():
    run_pane_checks("""
selectMount(-89799)
assert(requests == 1)
fire("CHAT_MSG_ADDON", "CCGAME", "BEASTRIDER:555")
assert(CompanionModelFrame.display == 555)
selectMount(14560)
fire("CHAT_MSG_ADDON", "CCGAME", "BEASTRIDER:111")
assert(CompanionModelFrame.creature == 14560 and not CompanionModelFrame.display)
selectMount(-89153)
assert(CompanionModelFrame.creature == -89153 and requests == 1)
hasPet = true
selectMount(-89799)
assert(requests == 1)
hasPet = nil
fire("UNIT_PET", "player")
assert(requests == 2)
fire("CHAT_MSG_ADDON", "CCGAME", "BEASTRIDER:0")
assert(CompanionModelFrame.display == 0)
""", """
CENTURION_FOREVER_PANE_ENABLED = false
CompanionModelFrame = CreateFrame("DressUpModel")
PetPaperDollFrameCompanionFrame = {mode="MOUNT"}
function hooksecurefunc(name, callback)
    assert(name == "PetPaperDollFrame_UpdateCompanionPreview")
    function selectMount(id)
        PetPaperDollFrameCompanionFrame.idMount = id
        CompanionModelFrame:SetCreature(id)
        callback()
    end
end
""")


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
    test_random_mount()
    test_stock_grid_favorites()
    test_saved_bars_keep_their_mount()
    test_unit_mount_previews()
    test_stock_mount_previews()
    test_forever_tab_hover()
    print("Forever tab hover and Pets & Mounts checks passed")
