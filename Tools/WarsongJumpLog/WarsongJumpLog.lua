-- Standalone WoW Forever timing companion. Only sample the local player,
-- only on request. Never infer missing Z, jump inputs, or blocked positions.
local clock = GetTimePreciseSec or GetTime
local timer = CreateFrame("Frame")
local active, start, last
local function readable(v)
    return not (issecretvalue and issecretvalue(v))
end
local function read(api,kind,...)
    if not api then return nil,"API missing" end
    local ok,a,b,c = pcall(api,...)
    if not ok then return nil,"API error" end
    if not readable(a) then return nil,"protected" end
    -- GetUnitSpeed returns several speeds. We only use the first.
    if kind ~= "xyz" then
        if type(a) == kind then return a end
        return nil,"no data"
    end
    if not readable(b) or not readable(c) then return nil,"protected" end
    if type(a) ~= "number" or type(b) ~= "number" or type(c) ~= "number" then
        return nil,"no data"
    end
    if a == 0 and b == 0 and c == 0 then return nil,"all zero" end
    return a,nil,b,c
end
local function sample(t)
    local speed,s = read(GetUnitSpeed,"number","player")
    local facing,yaw = read(GetPlayerFacing,"number")
    local air,a = read(IsFalling,"boolean")
    local x,pos,y,z = read(UnitPosition,"xyz","player")
    return {t=t,speed=speed,facing=facing,air=air,x=x,y=y,z=z},pos,s,yaw,a
end

local function check()
    local f,pos,s,yaw,a = sample(0)
    print("WSG log  XYZ "..(pos or "available")..", speed "..(s or "available")..
        ", facing "..(yaw or "available")..", airborne "..(a or "available"))
    if f.air ~= nil and not f.x then
        print("No XYZ for a ghost path. Airborne and ground timing are available.")
    end
    return f
end

local function report(take)
    local began,launch,landed
    local count = 0
    for i,f in ipairs(take) do
        if f.air == nil then
            began,landed = nil,nil
        elseif f.air then
            if i > 1 and take[i-1].air == false then
                began,launch = take[i-1],f.t
            end
        elseif began then
            count = count+1
            local speed = began.speed and ("%.2f yd/s"):format(began.speed) or "speed unknown"
            local yaw = began.facing and ("%.1f deg"):format(math.deg(began.facing)%360) or "facing unknown"
            local gap = landed and ("   grounded before hop ~%.3f s"):format(launch-landed) or ""
            if count <= 15 then
                print(("%d   %.2f s   %s   %s   airborne ~%.3f s%s"):format(
                    count,launch,speed,yaw,f.t-launch,gap))
            end
            landed = f.t
            began = nil
        end
    end
    print(("WSG log  %s   %d samples, %d complete airborne intervals"):format(take.label,#take,count))
end

local function finish()
    if not active then return end
    timer:Hide()
    if #active > 1 then
        if type(WarsongJumpLogDB) ~= "table" then WarsongJumpLogDB = {} end
        if #WarsongJumpLogDB >= 10 then table.remove(WarsongJumpLogDB,1) end
        table.insert(WarsongJumpLogDB,active)
        report(active)
    end
    active = nil
end

timer:Hide()
timer:RegisterEvent("PLAYER_LEAVING_WORLD")
timer:SetScript("OnEvent",finish)
timer:SetScript("OnUpdate",function()
    if not active then return end
    local t = clock()-start
    if t >= 60 then finish() return end
    if t-last < 0.015 then return end
    last = t
    active[#active+1] = sample(t)
end)

SLASH_WARSONGJUMPLOG1 = "/wsglog"
SlashCmdList.WARSONGJUMPLOG = function(text)
    local cmd,label = text:lower():match("^%s*(%w*)%s*([%w_%-]*)%s*$")
    if cmd == "check" then check() return end
    if cmd == "stop" then finish() return end
    if cmd == "discard" then active=nil timer:Hide() print("WSG log stopped without saving.") return end
    if cmd == "last" then
        local take = WarsongJumpLogDB and WarsongJumpLogDB[#WarsongJumpLogDB]
        if take then report(take) else print("No saved attempts.") end
        return
    end
    if cmd ~= "start" then
        print("/wsglog check, start agy6, stop, discard or last")
        return
    end
    if active then print("WSG log is already running.") return end
    local _,kind = IsInInstance()
    if kind ~= "pvp" then print("Start inside a battleground.") return end
    local first = check()
    if first.air == nil and not first.speed and not first.facing and not first.x then
        print("No player movement data available in this instance.")
        return
    end
    start,last = clock(),0
    active = {first,label=label ~= "" and label:sub(1,24) or "attempt",build=select(2,GetBuildInfo())}
    timer:Show()
    print("WSG log recording up to 60 seconds. Use /wsglog stop after landing.")
end
