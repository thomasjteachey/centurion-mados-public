"""Exercise Bram's frame and confirmation flow with a Lua 5.1 UI stub."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

UI = Path(__file__).resolve().parents[1] / "WoW/Source/Ui"
GAME = UI / "Centurion/Gameplay"
MODULE = "Realm/Modules/CenturionOutfitter.lua"

STUB = """
UISpecialFrames, StaticPopupDialogs = {}, {}
local methods = {}
function methods:CreateTexture() return CreateFrame() end
function methods:CreateFontString() return CreateFrame() end
function methods:SetText(text) self.text = text end
function methods:SetTexture(texture) self.texture = texture end
function methods:SetScript(script, f) self[script] = f end
function methods:ClearAllPoints() self.x = nil end
function methods:SetPoint(_, x, y) self.x, self.y = x, y end
function GetTalentTabInfo(i) return unpack(talentTabs[i]) end
function methods:Enable() self.disabled = false end
function methods:Disable() self.disabled = true end
function methods:IsShown() return self.shown end
function methods:Hide()
    if not self.shown then return end
    self.shown = false
    if self.OnHide then self:OnHide() end
end
function methods:Show() self.shown = true end
function CreateFrame(_, name)
    local o = {shown = true}
    setmetatable(o, {__index = function(_, k)
        if methods[k] then return methods[k] end
        if k:match("^Set") or k:match("^Register") or k == "EnableMouse" then return function() end end
    end})
    if name then _G[name] = o end
    return o
end
function StaticPopup_Show(dialog, message, _, data)
    popup = {def=StaticPopupDialogs[dialog], data=data, message=message}
    return popup
end
function StaticPopup_Hide() popup = nil end
function GetGossipOptions() return unpack(entries) end
function SelectGossipOption(i, _, confirm) sent={i, confirm} end
function CloseGossip() closed = true end
"""

TEST = """
local f, equip, respec = CenturionOutfitter, CenturionOutfitterEquip, CenturionOutfitterRespec
local focus, faction = CenturionOutfitterFocus, CenturionOutfitterFaction
local function show(id, active)
    sent = nil
    entries = {"Assassination (31/8/12) - Mutilate","trainer", "Combat (8/31/12) - Test","tabard",
               "Subtlety (8/12/31) - Test","trainer", "Preset already active", active and "gossip" or "trainer"}
    for i = 1, 14 do
        table.insert(entries, "Sources / "..(i > 7 and "Stamina" or "Damage").." / Hit 49 of 50")
        table.insert(entries, "tabard")
    end
    table.insert(entries, "Switch faction")
    table.insert(entries, "tabard")
    table.insert(entries, "Exit")
    table.insert(entries, "gossip")
    f:OnEvent("CENTURION_OUTFITTER_SHOW", id)
end
talentTabs = {{"Fire", "fire-icon"}, {"Frost", "frost-icon"}, {"Arcane", "arcane-icon"}}
show(1)
entries[1], entries[3], entries[5] = "Arcane", "Fire (17/31/3) - Combustion", "Frost"
f:OnEvent("CENTURION_OUTFITTER_SHOW", 1)
assert(CenturionOutfitterBuild1.icon.texture == "arcane-icon")
assert(CenturionOutfitterBuild2.icon.texture == "fire-icon" and CenturionOutfitterBuild2.line.shown)
assert(CenturionOutfitterBuild3.icon.texture == "frost-icon")
talentTabs = {{"Feral Combat", "bear"}, {"Restoration", "heal"}, {"Balance", "moon"}}
entries[1], entries[3], entries[5] = "Balance", "Feral", "Restoration"
f:OnEvent("CENTURION_OUTFITTER_SHOW", 4)
assert(CenturionOutfitterBuild2.icon.texture == "bear")
talentTabs = {{"Combat", "combat"}, {"Assassination", "assassination"}, {"Subtlety", "subtlety"}}
show(0)
assert(CenturionOutfitterBuild1.icon.texture == "assassination")
assert(f.shown and not sent and equip.index==11 and not respec.disabled)
assert(CenturionOutfitterBuild1.line.shown and not CenturionOutfitterBuild2.line.shown)
CenturionOutfitterBuild2:OnClick()
assert(sent[1]==2 and not sent[2])
show(1, true)
assert(respec.disabled and not equip.disabled)
assert(focus.thumb.x==3 and faction.thumb.x==3)
focus:OnClick()
assert(focus.thumb.x==23 and equip.index==18)
CenturionOutfitterFocusLeft:OnClick()
assert(focus.thumb.x==3 and equip.index==11)
CenturionOutfitterFocusRight:OnClick()
CenturionOutfitterFactionRight:OnClick()
assert(sent[1]==19 and not sent[2])
show(4)
assert(faction.thumb.x==23 and focus.thumb.x==23 and equip.index==18)
faction:OnClick()
assert(sent[1]==19 and not sent[2])
show(0)
for id=0,5 do
    for lean=0,1 do
        for mask=0,7 do
            show(id)
            if focus.value ~= (lean==1) then focus:OnClick() end
            for i=1,3 do
                local src = _G["CenturionOutfitterSource"..i]
                local on = math.floor(mask/2^(i-1))%2==1
                if src.on ~= on then src:OnClick() end
                assert(src.thumb.x==(on and 23 or 3))
            end
            assert(faction.disabled == (mask%4 < 2))
            if faction.disabled then faction:OnClick() end
            assert(not sent)
            equip:OnClick()
            if mask==0 then
                assert(equip.disabled and not popup and not respec.disabled)
                respec:OnClick()
                assert(popup.message:find("active talents") and not popup.message:find("destroyed"))
                popup.def.OnAccept(popup)
                assert(sent[1]==4 and sent[2])
            else
                assert(not equip.disabled and popup.message:find("permanently destroyed"))
                popup.def.OnAccept(popup)
                assert(sent[1]==4+mask+7*lean and sent[2])
                respec:OnClick()
                assert(not popup)
            end
        end
    end
end
show(0)
equip:OnClick()
local old = popup
focus:OnClick()
old.def.OnAccept(old)
assert(not sent and not popup)
equip:OnClick()
popup.def.OnCancel(popup)
popup.def.OnAccept(popup)
assert(not sent)
respec:OnClick()
old = popup
show(3)
old.def.OnAccept(old)
assert(not sent)
entries[2*equip.index] = "gossip"
f:OnEvent("CENTURION_OUTFITTER_SHOW", 3)
assert(equip.disabled and not respec.disabled)
respec:OnClick()
assert(popup.message:find("Mutilate"))
old = popup
f:OnEvent("GOSSIP_SHOW")
old.def.OnAccept(old)
assert(not f.shown and not sent and not closed)
show(2)
equip:OnClick()
f:Hide()
assert(closed and not popup)
show(5)
f:OnEvent("GOSSIP_CLOSED")
assert(not f.shown)
"""

if __name__ == "__main__":
    assert (GAME / "LoadOrder.txt").read_text().splitlines().count(MODULE) == 1
    assert "EVENT(CENTURION_OUTFITTER_SHOW, 763)" in (UI / "Types.h").read_text()
    gossip = (UI / "GossipInfo.cpp").read_text()
    assert "m_entryID == 920215" in gossip and "m_gossipID < outfitter + 6" in gossip
    assert "outfitter = 9202171" in gossip
    lua = LuaRuntime()
    for script in (STUB, (GAME / MODULE).read_text(), TEST):
        lua.execute(script)
    print("Passed 96 spec/faction/source/priority combinations, switches, confirmations, cancellation and close.")
