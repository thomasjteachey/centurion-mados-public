"""Run the two eye pickers against a Lua 5.1 frame stub, without a game build."""
from pathlib import Path
import re

from lupa.lua51 import LuaRuntime

ROOT = Path(__file__).resolve().parents[1]
WOW = ROOT / "WoW"
GLUE = WOW / "Source/Glue"
GAME = WOW / "Source/Ui/Centurion/Gameplay"

STUB = """
local methods = {}
function methods:CreateTexture() return CreateFrame("Texture", nil, self) end
function methods:CreateFontString() return CreateFrame("Text", nil, self) end
function methods:GetParent() return self.parent end
function methods:GetID() return self.id end
function methods:SetID(i) self.id = i end
function methods:SetSize(x,y) self.width, self.height = x,y end
function methods:SetWidth(x) self.width = x end
function methods:SetHeight(y) self.height = y end
function methods:SetPoint(...) self.point = {...} end
function methods:SetTexture(...) self.rgb = {...} end
function methods:SetFormattedText(fmt,...) self.text = string.format(fmt,...) end
function methods:Enable() self.enabled = true end
function methods:Disable() self.enabled = false end
function methods:Show() self.shown = true end
function methods:Hide() self.shown = false end
function methods:IsShown() return self.shown end
function methods:SetScript(key,fn) self[key] = fn end
methods.HookScript = methods.SetScript
function methods:Click() self:OnClick() end
for _,key in ipairs({"ClearAllPoints","EnableMouse","SetAllPoints","SetFrameStrata","SetAlpha",
                      "RegisterEvent","UnregisterAllEvents"}) do methods[key] = function() end end
function CreateFrame(kind, name, parent, template)
    local f = setmetatable({parent=parent, shown=true, children={}}, {__index=methods})
    if parent then table.insert(parent.children, f) end
    if name then _G[name] = f end
    if template then
        for _,part in ipairs({"Text","LeftButton","RightButton"}) do
            CreateFrame("Button", name .. part, f)
        end
    end
    return f
end
function hooksecurefunc(name, after)
    local before = _G[name]
    _G[name] = function(...) before(...) after(...) end
end
current, count, original = 3,10,3
function GetCharEyeColor(i)
    if count == 0 then return end
    i = i or current
    assert(i > 0 and i <= count)
    return current, count, 0xff6600, i == 19 and 0x5c836c or 0xff6600, current == original
end
function GetCharBodyShape() if body then return "CHEST", 0, 4 end end
function CharacterCreate_UpdateHairCustomization() end
function SetSelectedClass() end
function RandomizeCharCustomization() end
function CycleCharCustomization(id,delta,index)
    assert(id == 7)
    current = index or (current - 1 + delta) % count + 1
end
CharCreateRandomizeButton = CreateFrame("Button",nil,CreateFrame("Frame"))
for i=1,5 do CreateFrame("Frame","CharacterCustomizationButtonFrame"..i,nil,true) end
"""


def test_creation():
    lua = LuaRuntime()
    lua.execute(STUB)
    lua.execute((GLUE / "CenturionCharacterBody.h").read_text().split('R"lua(')[1].split(')lua"')[0])
    lua.execute("""
        body = true
        CharacterCreate_UpdateHairCustomization()
        local eyes = CharacterCustomizationButtonFrame7
        assert(eyes:IsShown() and CharacterCustomizationButtonFrame6:IsShown())
        assert(CharacterCustomizationButtonFrame7Text.text == "Eye Color 3/10")
        local chip, palette = eyes.children[4], eyes.children[5]
        assert(not palette:IsShown())
        chip:Click()
        assert(palette:IsShown())
        palette.children[11]:Click()
        assert(current == 10 and not palette:IsShown())
        CycleCharCustomization(7,1)
        assert(current == 1)
        count, current = 19, 19
        RandomizeCharCustomization()
        assert(chip.left.rgb[1] ~= chip.right.rgb[1])
        body, count, current = false, 13, 1
        CharacterCreate_UpdateHairCustomization()
        assert(not CharacterCustomizationButtonFrame6:IsShown() and eyes:IsShown())
        assert(not palette.children[20]:IsShown())
        count = 0
        SetSelectedClass()
        assert(not eyes:IsShown())
        assert(CharacterCustomizationButtonFrame1LeftButton.height == 32)
    """)


def test_barber():
    lua = LuaRuntime()
    lua.execute(STUB + """
        GetBarberEyeColor = GetCharEyeColor
        function SetNextBarberShopStyle(id, back, index)
            assert(id == 5 and not back)
            current = index
        end
        function BarberShop_UpdateCost()
            BarberShopFrameOkayButton:Disable()
            BarberShopFrameResetButton:Disable()
        end
        BarberShopFrame = CreateFrame("Frame")
        BarberShopFrameOkayButton = CreateFrame("Button")
        BarberShopFrameResetButton = CreateFrame("Button")
    """)
    path = "Realm/Modules/CenturionBarberEyes.lua"
    assert (GAME / "LoadOrder.txt").read_text().splitlines().count(path) == 1
    lua.execute((GAME / path).read_text())
    lua.execute("""
        local panel = CenturionBarberEyeColor
        BarberShop_UpdateCost()
        assert(panel:IsShown() and not BarberShopFrameOkayButton.enabled)
        panel.children[12]:Click()
        assert(current == 10 and BarberShopFrameOkayButton.enabled and BarberShopFrameResetButton.enabled)
        current = original
        BarberShop_UpdateCost()
        assert(not BarberShopFrameOkayButton.enabled and not BarberShopFrameResetButton.enabled)
        count = 0
        BarberShop_UpdateCost()
        assert(not panel:IsShown())
    """)


def test_palette():
    source = (WOW / "Common/ComponentCore/EyeColors.h").read_text()
    palettes = {}
    for race, count, values in re.findall(r"Palette race(\d+) = \{(\d+), \{([^}]+)", source):
        colors = [int(rgb, 16) for rgb in values.split(",")]
        assert len(colors) == int(count)
        palettes[int(race)] = colors
    assert {race: len(v) for race, v in palettes.items()} == {1:19, 2:15, 3:19, 6:7, 7:13, 8:10, 10:11}
    skyborne = source.split("Palette skyborne = {9, {")[1].split("}")[0]
    assert "race == 23 || race == 24" in source
    assert len(set(skyborne.split(","))) == 9
    for skin in range(81):
        for eye in range(1, 10):
            extra = (eye - 1) * 9 + skin % 9
            assert extra % 9 == skin % 9 and extra // 9 + 1 == eye
    troll = source.split("case 17: {")[1].split("skin0[] = {")[1].split("}")[0]
    assert [palettes[8][int(i) - 1] for i in troll.split(",")] == [0xff6600] * 5 + [0x872620]


if __name__ == "__main__":
    test_palette()
    test_creation()
    test_barber()
    print("Eye palettes and Lua 5.1 creation and barber controls passed")
