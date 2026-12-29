"""Two independent UI states passing addon whispers in memory, never to players."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

GAME = Path(__file__).resolve().parents[1] / "WoW/Source/Ui/Centurion/Gameplay"
assert 'RegisterForSavePerCharacter("CENTURION_WarsongShared")' in (GAME / "SavedVariables.lua").read_text()


def client(name):
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.globals().name = name
    lua.execute("""
    SlashCmdList,StaticPopupDialogs,frames,buttons,output={},{},{},{},{}
    function print(s) output[#output+1]=s end
    function UnitName() return name end
    local clock=0
    function GetTime() clock=clock+.1 return clock end
    function GetBuildInfo() return "", "12343" end
    function CenturionWarsongGhost(op,...)
        if op==nil and inside then return 1403,1508,333,0,.21,7 end
        if op then drawn={op,...} return true end
    end
    function CreateFrame(kind,id)
        local f=setmetatable({visible=true,disabled=false},{__index=function() return function() end end})
        function f:Show() self.visible=true end
        function f:Hide() self.visible=false end
        function f:IsShown() return self.visible end
        function f:Enable() self.disabled=false end
        function f:Disable() self.disabled=true end
        function f:SetScript(e,func) self[e]=func end
        function f:SetText(s) self.text=s end
        function f:CreateFontString() return CreateFrame() end
        function f:RegisterEvent(e) if e=="CHAT_MSG_ADDON" then driver=self end end
        if kind=="Button" then buttons[#buttons+1]=f end
        if id then _G[id]=f end
        return f
    end
    function click(label)
        for _,b in ipairs(buttons) do
            if b.text==label then assert(not b.disabled) b:OnClick() return end
        end
        error(label)
    end
    function StaticPopup_Show(id,text,_,key)
        local box=CreateFrame()
        function box:GetText() return "Bob" end
        local p={editBox=box,data=key}
        StaticPopupDialogs[id].OnShow(p)
        StaticPopupDialogs[id].OnAccept(p)
    end
    queue={}
    function SendAddonMessage(tag,msg,ch,peer)
        assert(ch=="WHISPER" and #tag+#msg+1<=255)
        queue[#queue+1]={tag,msg,ch,peer}
    end
    function nextPacket()
        if #queue>0 then return unpack(table.remove(queue,1)) end
    end
    function tick(dt) if driver.visible then driver:OnUpdate(dt) end end
    function receive(tag,msg,ch,from) driver:OnEvent("CHAT_MSG_ADDON",tag,msg,ch,from) end
    """)
    for part in ["Takes", "Sharing", "Ghost"]:
        lua.execute((GAME / "Realm/Modules" / f"Warsong{part}.lua").read_text())
    lua.execute("cmd=SlashCmdList.CENTURIONWARSONGJUMP")
    return lua


alice, bob = client("Alice"), client("Bob")
a,b = alice.globals(),bob.globals()


def transmit(sender, receiver):
    tag,msg,channel,target = sender.nextPacket()
    assert target.lower() == receiver.name.lower()
    receiver.receive(tag,msg,channel,sender.name)
    return msg


alice.execute("""
local t={}
for i=0,3600 do
    local jump=i%90==15
    local mask=jump and 385 or i%90>15 and i%90<65 and 129 or 1
    t[#t+1]={1403+math.sin(i/50),1508+math.cos(i/80),333+i%90/100,
        yaw=i%628/100,speed=7,mask=mask,t=i/60}
end
CenturionWarsongTakes.save(461,t)
original=CENTURION_WarsongTakes[461]
""")
bob.execute('CENTURION_WarsongTakes={[461]="personal"}')
a.cmd("share Bob agy")
offer = transmit(a,b)
a.tick(1)
assert a.nextPacket() is None and b.CENTURION_WarsongShared is None
b.cmd("decline")
transmit(b,a)
assert b.CENTURION_WarsongTakes[461] == "personal"

# Offer via the actual panel, then receive in the lobby.
alice.execute('inside=true cmd("agy") click("Share")')
offer = transmit(a,b)
b.cmd("accept")
ack = b.nextPacket()
a.receive(*ack[:3],"Other")
a.tick(.1)
assert a.nextPacket() is None
a.receive(*ack[:3],"Bob")
count = 0
while not b.CENTURION_WarsongShared[1]:
    a.tick(.05)
    msg = transmit(a,b)
    assert msg.startswith("D:")
    count += 1
    assert count < 700
transmit(b,a)
assert "received" in a.output[len(a.output)]
assert b.CENTURION_WarsongTakes[461] == "personal"
bob.execute("""
local number,take=CenturionWarsongTakes.share.get(1)
assert(number==24 and #take==3601 and #take.jumps==40 and take.author=="Alice")
CenturionWarsongTakes.save(999,take)
cmd("shared 1")
assert(not CenturionWarsongPractice.visible)
inside=true
cmd("shared")
local panel=CenturionWarsongPractice
assert(panel.visible)
panel:OnUpdate(.02)
assert(drawn and #drawn==7)
click("Loop jump")
click("Slow")
panel:OnUpdate(.02)
assert(drawn[6]==.5)
click("Guide")
click("Shared")
cmd("info")
assert(output[#output]:find("Jump 1/40"))
""")
assert b.CENTURION_WarsongTakes[999] == a.original
print("Full minute, saved samples identical after",count,"whispers")

# Corruption must not replace a good ghost or acknowledge success.
a.cmd("share Bob 7:41")
transmit(a,b)
b.cmd("accept")
transmit(b,a)
for i in range(count):
    a.tick(.05)
    tag,msg,ch,target = a.nextPacket()
    if i==0:
        msg=msg[:-1]+("B" if msg[-1]=="A" else "A")
    b.receive(tag,msg,ch,"Alice")
assert "Invalid ghost" in b.output[len(b.output)]
assert len(b.CENTURION_WarsongShared)==1 and b.nextPacket() is None
a.tick(31)
assert "timed out" in a.output[len(a.output)]
b.cmd("forget 1")
assert len(b.CENTURION_WarsongShared)==0 and b.CENTURION_WarsongTakes[461]=="personal"
print("Decline, sender check, checksum, timeout, playback and separate library passed")
