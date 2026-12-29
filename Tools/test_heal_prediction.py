"""Exercise embedded heal and shield overlays with Lua 5.1, without a client build."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

GAME = Path(__file__).resolve().parents[1] / "WoW/Source/Ui/Centurion/Gameplay"
MODULES = GAME / "Realm/Modules"

STUBS = """
now = 0
function GetTime() return now end
local guids = {
	player = "00000000000000AA", target = "00000000000000BB",
	party1 = "00000000000000BB", raid2 = "00000000000000BB",
	focus = "00000000000000CC", pet = "F140000000000011",
}
function UnitGUID(unit) return guids[unit] and "0x"..guids[unit] end
function UnitExists(unit) return guids[unit] ~= nil end
function UnitIsDeadOrGhost(unit) return dead == unit end
SlashCmdList = {}
local frames = {}
local methods = {}
function CreateFrame(kind)
	local f = setmetatable({hooks={}, textures={}, width=100, hp=500, max=1000}, {__index=methods})
	if kind == "Frame" then table.insert(frames, f) end
	return f
end
function methods:RegisterEvent(event) self[event] = true end
function methods:SetScript(event, fn) self.hooks[event] = fn end
function methods:HookScript(event, fn)
	local prev = self.hooks[event]
	self.hooks[event] = function(...) if prev then prev(...) end; fn(...) end
end
function methods:HasScript() return true end
function methods:Fire(event) if self.hooks[event] then self.hooks[event](self) end end
function methods:CreateTexture()
	local t = CreateFrame("Texture")
	table.insert(self.textures, t)
	return t
end
function methods:CreateFontString() return CreateFrame("Text") end
function methods:SetPoint(_, _, _, x) self.x = x end
function methods:ClearAllPoints() self.x = nil end
function methods:SetWidth(w) self.width = w end
function methods:SetHeight(h) self.height = h end
function methods:SetTexture(...) self.color = {...} end
function methods:SetVertexColor() end
function methods:SetBlendMode() end
function methods:SetText() end
function methods:SetTextColor() end
function methods:GetStringWidth() return 5 end
function methods:GetValue() return self.hp end
function methods:GetWidth() return self.width end
function methods:GetHeight() return 12 end
function methods:GetMinMaxValues() return 0, self.max end
function methods:Show() self.hidden = false end
function methods:Hide() self.hidden = true end
function methods:IsVisible() return not self.hidden end
function hooksecurefunc(name, fn) assert(name == "UnitFrameHealthBar_Initialize"); init = fn end
function event(name, ...)
	for _, f in ipairs(frames) do
		if f[name] then f.hooks.OnEvent(f, name, ...) end
	end
end
function advance(t)
	now = t
	for _, f in ipairs(frames) do f:Fire("OnUpdate") end
end
function message(line, sender) event("CHAT_MSG_ADDON","CCGAME",line,"WHISPER",sender or "") end
function switch(guid) guids.target = guid; event("PLAYER_TARGET_CHANGED") end
for _, name in ipairs({"PlayerFrame","TargetFrame","FocusFrame","PartyMemberFrame1","PetFrame"}) do
	_G[name.."HealthBar"] = CreateFrame("StatusBar")
end
"""

CASES = """
local target, party = TargetFrameHealthBar, PartyMemberFrame1HealthBar
local function near(a,b) assert(math.abs(a-b) < 0.0001, tostring(a).." vs "..tostring(b)) end
local function segment(t,x,w)
	assert(t:IsVisible())
	near(t.x,x); near(t.width,w)
end
local views = CenturionHealPrediction
local v = views[target]
local me, other = "HP:00000000000000AA:", "HP:00000000000000CC:"
local dest = ":00000000000000BB:"
local shield, glow = target.textures[5], target.textures[7]
message("ABST:0x00000000000000BB:350")
segment(shield,50,35)
message(me.."1:2000"..dest.."200:0", "Impostor")
message(me.."1:2000:bad")
assert(not UnitGetIncomingHeals("party1"))
message(other.."7:1500"..dest.."400:0")
segment(v.others,50,40)
segment(shield,90,10)
assert(glow:IsVisible())
message(me.."1:2000"..dest.."200:0")
assert(UnitGetIncomingHeals("target")==600 and UnitGetIncomingHeals("target","player")==200)
assert(UnitGetIncomingHeals("party1","focus")==400 and not UnitGetIncomingHeals("target","missing"))
segment(v.mine,50,20); segment(v.others,70,30)
segment(views[party].mine,50,20)
assert(not shield:IsVisible() and glow:IsVisible())
near(v.mine.color[2],211/255); near(v.others.color[3],142/255)
local raid = CreateFrame("StatusBar")
init("raid2",raid); init("raid2",raid)
assert(#raid.textures==4)
segment(views[raid].others,70,35)
near(views[raid].mine.color[1],11/255)
target.width=120; target:Fire("OnSizeChanged")
segment(v.mine,60,24)
target.hp=250; target:Fire("OnValueChanged")
segment(v.others,54,48)
target.max=2000; target:Fire("OnMinMaxChanged")
segment(v.others,27,24)
target.width=100; target.hp=500; target.max=1000
switch("00000000000000CC")
assert(not v.mine:IsVisible() and not v.others:IsVisible() and not shield:IsVisible())
assert(views[party].mine:IsVisible())
switch("00000000000000BB")
segment(v.mine,50,20)
message(me.."1:2000:F140000000000011:110:0")
segment(views[PetFrameHealthBar].mine,50,11)
message(other.."7:0")
segment(shield,70,30)
assert(not v.others:IsVisible())
message(me.."1:0")
segment(shield,50,35)
assert(not glow:IsVisible() and not views[PetFrameHealthBar].mine:IsVisible())
message(me.."2:2000"..dest.."100:250")
segment(v.mine,25,10); segment(v.blocked,35,15); segment(shield,50,35)
message(me.."3:2000"..dest.."120:600")
message(me.."2:0")
segment(v.mine,0,12); assert(v.glow:IsVisible())
dead="target"; target:Fire("OnValueChanged"); assert(not v.mine:IsVisible())
dead=nil; target:Fire("OnShow"); segment(v.mine,0,12)
advance(1.5); message(me.."3:1200"); advance(2.1); assert(v.mine:IsVisible())
advance(2.71); assert(not v.mine:IsVisible() and not UnitGetIncomingHeals("target"))
message(me.."4:2000"..dest.."100:0")
target.unit="pet"; event("UNIT_ENTERED_VEHICLE","target"); assert(not v.mine:IsVisible())
target.unit="target"; event("UNIT_EXITED_VEHICLE","target"); segment(v.mine,50,10)
event("PLAYER_ENTERING_WORLD")
message(other.."8:2000"..dest.."100:250")
segment(v.others,25,10); segment(views[raid].others,50,10)
event("PLAYER_ENTERING_WORLD")
assert(not UnitGetIncomingHeals("target") and not v.mine:IsVisible())
"""


def test_heal_prediction():
    order = (GAME / "LoadOrder.txt").read_text().splitlines()
    lua = LuaRuntime()
    lua.execute(STUBS)
    for name in ("CenturionHealPrediction.lua", "CENTURION_AbsorbBar.lua"):
        lua.execute((MODULES / name).read_text(encoding="utf-8"))
    assert order.index("Realm/Modules/CenturionHealPrediction.lua") < order.index("Realm/Modules/CENTURION_AbsorbBar.lua")
    lua.execute(CASES)


if __name__ == "__main__":
    test_heal_prediction()
    print("Heal prediction and shield overlays passed")
