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
function methods:SetScript(script, f) self[script] = f end
function methods:SetChecked(value) self.checked = value end
function methods:GetChecked() return self.checked end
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
end
function StaticPopup_Hide() popup = nil end
function GetGossipOptions() return unpack(entries) end
function SelectGossipOption(i, _, confirm) sent={i, confirm} end
function CloseGossip() closed = true end
"""

TEST = """
local f = CenturionOutfitter
local function show(id) f:OnEvent("CENTURION_OUTFITTER_SHOW", id) end
entries = {"Keep talents - Combat","tabard", "Assassination (31/8/12) - Mutilate","trainer",
           "Combat","trainer","Subtlety","trainer","Never mind.","gossip"}
show(0)
assert(f.shown and not sent)
CenturionOutfitterBuild2:OnClick()
assert(sent[1]==2 and not sent[2])
entries={}
for i=1,14 do
    table.insert(entries, "All sources / Damage / Hit 50 of 50")
    table.insert(entries, "tabard")
end
entries[29], entries[30] = "Back", "gossip"
entries[31], entries[32] = "Use Horde Rank 13 armor", "tabard"
sent = nil
show(4)
local apply = CenturionOutfitterApply
assert(apply.index==7 and apply.text=="Respec and equip")
for mask=0,7 do
    for i=1,3 do
        local box = _G["CenturionOutfitterSource"..i]
        box:SetChecked(math.floor(mask / 2^(i-1))%2==1)
        box:OnClick()
    end
    if math.floor(mask/2)%2 == 0 then
        assert(CenturionOutfitterHorde.disabled and CenturionOutfitterAlliance.disabled)
    else
        assert(not CenturionOutfitterHorde.disabled and CenturionOutfitterAlliance.disabled)
    end
    CenturionOutfitterOutput:OnClick()
    if mask==0 then
        assert(apply.disabled and not apply.index)
    else
        assert(not apply.disabled and apply.index==mask)
        CenturionOutfitterStamina:OnClick()
        assert(apply.index==mask+7)
    end
end
apply:OnClick()
assert(not sent and popup.message:find("Mutilate") and popup.def.text:find("permanently destroyed"))
popup.def.OnCancel(popup)
popup.def.OnAccept(popup)
assert(not sent)
apply:OnClick()
local old = popup
f:OnEvent("GOSSIP_CLOSED")
old.def.OnAccept(old)
assert(not sent and not f.shown and not closed)
entries={"Assassination (31/8/12) - Mutilate","trainer","Never mind.","gossip"}
show(0)
CenturionOutfitterBuild1:OnClick()
entries={}
for i=1,14 do
    table.insert(entries, "All sources / Damage / Hit 50 of 50")
    table.insert(entries, "tabard")
end
entries[29], entries[30] = "Back", "gossip"
entries[31], entries[32] = "Use Horde Rank 13 armor", "tabard"
show(4)
apply:OnClick()
popup.def.OnAccept(popup)
assert(sent[1]==14 and sent[2])
show(1)
CenturionOutfitterHorde:OnClick()
assert(sent[1]==16 and not sent[2] and apply.disabled)
show(7)
assert(apply.text=="Equip gear" and apply.index==14)
assert(CenturionOutfitterHorde.disabled and not CenturionOutfitterAlliance.disabled)
CenturionOutfitterAlliance:OnClick()
assert(sent[1]==16 and not sent[2])
show(10)
assert(apply.text=="Respec and equip" and apply.index==14)
CenturionOutfitterBack:OnClick()
assert(sent[1]==15 and not sent[2])
entries[1]="Honor / Healing / Unavailable"
show(1)
CenturionOutfitterOutput:OnClick()
assert(CenturionOutfitterOutput.text:find("Healing") and apply.text=="Equip gear")
entries[13]="All sources / Healing / Unavailable"
show(1)
assert(apply.disabled)
f:Hide()
assert(closed)
entries={"Arms","trainer","Fury","trainer","Protection","trainer","Never mind.","gossip"}
show(0)
assert(CenturionOutfitterBuild3.shown and not CenturionOutfitterBuild4.shown)
f:OnEvent("GOSSIP_SHOW")
assert(not f.shown)
"""

if __name__ == "__main__":
    assert (GAME / "LoadOrder.txt").read_text().splitlines().count(MODULE) == 1
    assert "EVENT(CENTURION_OUTFITTER_SHOW, 763)" in (UI / "Types.h").read_text()
    assert "m_entryID == 920215" in (UI / "GossipInfo.cpp").read_text()
    assert "outfitter + 12" in (UI / "GossipInfo.cpp").read_text()
    assert "outfitter = 9202150" in (UI / "GossipInfo.cpp").read_text()
    lua = LuaRuntime()
    for script in (STUB, (GAME / MODULE).read_text(), TEST):
        lua.execute(script)
    print("Passed build picker, 14 options, both armor styles, empty/unavailable, confirm, cancel, stale popup, back and close.")
