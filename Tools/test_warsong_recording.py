"""Exercise the embedded Warsong recorder and controls with Lua 5.1."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

ROOT = Path(__file__).resolve().parents[1]
GAME = ROOT / "WoW/Source/Ui/Centurion/Gameplay"
ORDER = (GAME / "LoadOrder.txt").read_text().splitlines()
MODULES = [f"Realm/Modules/Warsong{name}.lua" for name in ("Takes", "Sharing", "Ghost")]
assert ORDER.index(MODULES[0]) < ORDER.index(MODULES[1]) < ORDER.index(MODULES[2])
assert 'RegisterForSavePerCharacter("CENTURION_WarsongTakes")' in (GAME / "SavedVariables.lua").read_text()

L = LuaRuntime(unpack_returned_tuples=True)
L.execute("""
build = "12342"
StaticPopupDialogs = {}
buttons,labels,SlashCmdList = {},{},{}
function GetBuildInfo() return "",build end
function CreateFrame(kind,name)
    local f = setmetatable({}, {__index=function() return function() end end})
    function f:Show() self.shown=true end
    function f:Hide() self.shown=false end
    function f:IsShown() return self.shown end
    function f:Enable() self.disabled=false end
    function f:Disable() self.disabled=true end
    function f:SetText(s) self.text=s end
    function f:SetValue(v) assert(v>=0 and v<=1) end
    function f:SetScript(event,fn) self[event]=fn end
    function f:CreateFontString()
        local label=CreateFrame()
        table.insert(labels,label)
        return label
    end
    if kind=="Button" then table.insert(buttons,f) end
    if name then _G[name]=f end
    return f
end
function click(name)
    for _,b in ipairs(buttons) do
        if b.text==name then assert(b.disabled~=true) b:OnClick() return end
    end
    error(name)
end
function CenturionWarsongGhost(op,...)
    if op==false then armed=false last=nil return end
    if not pos then return end
    if op==nil then return unpack(pos) end
    if op=="record" then armed=true return unpack(frame) end
    if op=="sample" then assert(armed) return unpack(frame) end
    assert(not armed)
    last={op,...}
    assert(#last==7 and math.abs(last[4])<=7 and last[5]>=1 and last[5]<=7)
    assert(last[6]>=.25 and last[6]<=2 and last[7]>=0 and last[7]<=.8)
    return true
end
""")
for build in ("12342", "12343"):
    L.globals().build = build
    for module in MODULES:
        L.execute((GAME / module).read_text(encoding="utf-8"))
    if build == "12342":
        assert L.globals().CenturionWarsongTakes is None
        assert L.globals().SlashCmdList.CENTURIONWARSONGJUMP is None

L.execute("""
local cmd=SlashCmdList.CENTURIONWARSONGJUMP
local f=CenturionWarsongPractice
local T=CenturionWarsongTakes
pos={1404,1509,333,0,.306,7}
frame={1404,1509,333,6.27,0,0}
cmd("agy")
assert(labels[1].text:find("24/65"))
click("Record")
assert(armed and not last)
f:OnUpdate(.05)
frame={1403.8,1509,333.1,.01,7,1}
f:OnUpdate(.05)
-- Exact launch between ticks. The next frame is airborne.
frame={1403.4,1509,333.5,.03,7,133,1403.61,1509,333.2,.02,7,133,30}
f:OnUpdate(.06)
frame={1402.5,1509,334.3,.04,7,128}
f:OnUpdate(.15)
frame={1400,1509,334,.05,0,0}
f:OnUpdate(.45)
click("Finish")
assert(not armed and not CENTURION_WarsongTakes)
assert(labels[1].text:find("Preview"))
f:OnUpdate(1.635)
f:OnUpdate(0)
assert(last[5]==3 and labels[2].text:find("JUMP"))
assert(labels[3].text:find("Forward Strafe L"))
cmd("info")
click("Save")
local saved=CENTURION_WarsongTakes[461]
local take=T.load(461)
assert(#take.jumps==1 and take[take.jumps[1]][1]==1403.61)
assert(math.abs(take[take.jumps[1]].t-.13)<1e-6)
local x,y,z,yaw=T.pose(take,.075)
assert(math.abs(x-1403.9)<.001 and (yaw<.02 or yaw>6.26))
click("Guide")
assert(labels[1].text:find("7:41"))
click("My ghost")
click("Loop jump")
click("Slow")
f:OnUpdate(.1)
assert(last[6]==.5)
click("Full route")
click("Route >")
assert(not labels[1].text:find("Mine"))
click("< Route")
assert(labels[1].text:find("Mine"))
cmd("record")
cmd("retry")
cmd("discard")
assert(not armed and CENTURION_WarsongTakes[461]==saved)
cmd("record")
f:OnUpdate(.1)
cmd("finish")
assert(not armed and CENTURION_WarsongTakes[461]==saved)
cmd("record")
f:OnEvent("PLAYER_LEAVING_WORLD")
assert(not armed and not f:IsShown())
cmd("record")
pos=nil
f:OnUpdate(.1)
assert(not armed and not f:IsShown())
CENTURION_WarsongTakes[461]="1|not a trace;"
assert(not T.load(461))
CENTURION_WarsongTakes[461]=saved
-- Individual loops must select the correct jump of a longer recording.
local take2="1|0,1,2,3,0,7,1;0.5,2,2,3,0,7,385;1,4,2,4,0,7,1;"..
    "1.3,5,2,4,0,7,385;2,8,2,5,0,0,0;"
CENTURION_WarsongTakes[540]=take2
local h=T.load(540)
assert(#h.jumps==2)
local a,b=T.window(h,1)
assert(b<1.3 and b>=1)
local _,_,_,_,anim,step,launch=T.pose(h,1.3,2)
assert(step==2 and anim==3 and launch[1]==5)
print("Warsong recording, preview, save, replay, input and cleanup passed")
""")

# Forever can hide position in instances. Ensure a partially restricted
# client still produces usable timing data, with no guessed coordinates.
F = LuaRuntime(unpack_returned_tuples=True)
F.execute("""
SlashCmdList={}
function CreateFrame()
    timer={}
    function timer:Show() self.visible=true end
    function timer:Hide() self.visible=false end
    function timer:RegisterEvent(event) self.event=event end
    function timer:SetScript(k,v) self[k]=v end
    return timer
end
now=0
function GetTime() return now end
function GetBuildInfo() return "1.60.1","71619" end
function IsInInstance() return true,"pvp" end
function GetUnitSpeed() return 7 end
function GetPlayerFacing() return 3.447 end
function IsFalling() return now>.1 and now<.7 end
function UnitPosition() error("restricted") end
""")
F.execute((ROOT / "Tools/WarsongJumpLog/WarsongJumpLog.lua").read_text())
F.execute("""
local cmd=SlashCmdList.WARSONGJUMPLOG
cmd("start agy6")
assert(timer.visible)
for i=1,50 do now=i/50 timer:OnUpdate() end
cmd("stop")
local trace=WarsongJumpLogDB[1]
assert(not timer.visible and trace.label=="agy6" and #trace==51)
assert(trace[1].x==nil and trace[1].air==false and trace[8].air)
assert(trace[1].speed==7 and trace[1].facing==3.447)
local secret={}
function issecretvalue(v) return v==secret end
function GetPlayerFacing() return secret end
function UnitPosition() return 1,2,3 end
cmd("start test")
now=2
timer:OnUpdate()
timer:OnEvent()
assert(WarsongJumpLogDB[2][1].x==1 and WarsongJumpLogDB[2][1].facing==nil)
cmd("start test")
cmd("discard")
assert(#WarsongJumpLogDB==2)
local lines={}
local function output() return table.concat(lines," ") end
local show=print
print=function(line) lines[#lines+1]=line end
function GetUnitSpeed() return 0,secret,secret end
function UnitPosition() return 1,secret,3 end
GetPlayerFacing=nil
cmd("check")
assert(output():find("XYZ protected, speed available, facing API missing, airborne available",1,true))
function GetUnitSpeed() return 7,secret end
function GetPlayerFacing() return 0 end
function UnitPosition() return 0,0,0 end
cmd("start sprint")
now=3 timer:OnUpdate()
cmd("stop")
local frame=WarsongJumpLogDB[3][1]
assert(frame.speed==7 and frame.facing==0 and not frame.x and not frame.y and not frame.z)
assert(output():find("XYZ all zero",1,true))
lines={}
function GetUnitSpeed() return secret,7 end
function GetPlayerFacing() return nil end
function UnitPosition() error("restricted") end
function IsFalling() return (now>=3.1 and now<3.5) or (now>=3.6 and now<4) end
cmd("start double")
assert(output():find("XYZ API error, speed protected, facing no data, airborne available",1,true))
for i=151,205 do now=i/50 timer:OnUpdate() end
cmd("stop")
local double=WarsongJumpLogDB[4]
assert(#double==56 and not double[1].speed and not double[1].x and not double[1].facing)
assert(output():find("airborne ~0.400 s   grounded before hop ~0.100 s",1,true))
assert(output():find("2 complete airborne intervals",1,true))
double[29].air=nil
lines={}
cmd("last")
assert(not output():find("grounded before hop",1,true))
print=show
print("Forever partial, restricted and available data passed")

-- Exercise the per-frame HUD with no access to speed, position or yaw.
local recorder=timer
local hud, clicks, air = nil,0,false
local function noop() end
local function region()
    return {SetPoint=noop,SetAllPoints=noop,SetTextColor=noop,SetColorTexture=noop,
        SetSize=function(self,w,h) assert(w>=1 and w<=286) end,
        SetText=function(self,text) self.text=text end}
end
function CreateFrame()
    hud=region()
    hud.Show,hud.Hide,hud.SetScript=recorder.Show,recorder.Hide,recorder.SetScript
    hud.CreateTexture=region
    function hud:CreateFontString()
        local font=region()
        if not self.title then self.title=font else self.note=font end
        return font
    end
    return hud
end
function IsFalling() return air end
SOUNDKIT={IG_MAINMENU_OPTION_CHECKBOX_ON=7}
function PlaySound(id) assert(id==7) clicks=clicks+1 end
local function tick(t,v,expected)
    now,air=t,v
    hud:OnUpdate()
    assert(hud.title.text:find(expected,1,true),hud.title.text)
end
cmd("coach")
assert(hud.visible and not recorder.visible)
tick(5,false,"Ready")
tick(5.1,true,"Airborne")
tick(5.5,false,"Landed")
assert(clicks==0 and hud.note.text:find("400 ms"))
cmd("mark")
cmd("target -1")
cmd("sound")
tick(5.51,true,"Airborne")
assert(hud.note.text:find("Ground gap  10 ms") and hud.note.text:find("Target  400 ms"))
tick(5.78,true,"Airborne")
assert(clicks==0)
tick(5.79,true,"Get ready")
tick(5.92,true,"Still airborne")
tick(5.95,false,"Landed")
assert(clicks==1)
cmd("clear")
tick(6.2,true,"Airborne")
tick(6.3,secret,"Timing unavailable")
tick(6.4,true,"Already airborne")
tick(6.5,false,"Ready")
assert(clicks==1)
cmd("start hgy")
tick(6.6,true,"Airborne")
recorder:OnUpdate()
tick(7,false,"Landed")
recorder:OnUpdate()
cmd("stop")
assert(clicks==2 and hud.visible and not recorder.visible and #WarsongJumpLogDB==5)
tick(8,false,"Last air   400 ms")
cmd("target 620")
tick(8.02,true,"Airborne")
assert(hud.note.text:find("620 ms"))
cmd("coach")
assert(not hud.visible)
cmd("coach")
assert(hud.title.text=="Already airborne")
recorder:OnEvent()
assert(not hud.visible)
print("Forever live contact, 10 ms gap, target cue, missing data and simultaneous recording passed")
""")
