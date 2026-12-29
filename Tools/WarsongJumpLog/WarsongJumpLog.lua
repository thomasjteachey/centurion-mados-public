-- Standalone WoW Forever timing companion. Only sample the local player,
-- only on request. Never infer missing Z, jump inputs, or blocked positions.
local clock = GetTimePreciseSec or GetTime
local timer = CreateFrame("Frame")
local active, start, last
local function readable(v)
    return not (issecretvalue and issecretvalue(v))
end
local function number(v)
    return readable(v) and type(v) == "number" and v or nil
end
local function read(api,...)
    if not api then return end
    local ok,a,b,c = pcall(api,...)
    if ok and readable(a) and readable(b) and readable(c) then return a,b,c end
end
local function sample(t)
    local speed = read(GetUnitSpeed,"player")
    local facing = read(GetPlayerFacing)
    local falling = read(IsFalling)
    local f = {t=t,speed=number(speed),facing=number(facing)}
    if type(falling) == "boolean" then f.air = falling end
    local x,y,z = read(UnitPosition,"player")
    if number(x) and number(y) and number(z) and not (x == 0 and y == 0 and z == 0) then
        f.x,f.y,f.z = x,y,z
    end
    return f
end

local function status(f)
    local function field(label,value)
        return label.." "..(value ~= nil and "available" or "unavailable")
    end
    print("WSG log  "..table.concat({field("XYZ",f.x),field("speed",f.speed),
        field("facing",f.facing),field("airborne",f.air)},", "))
end

local function report(take)
    local began,count = nil,0
    for i,f in ipairs(take) do
        if f.air == nil then
            began = nil
        elseif f.air then
            if i > 1 and take[i-1].air == false then began = take[i-1] end
        elseif began then
            count = count+1
            local speed = began.speed and ("%.2f yd/s"):format(began.speed) or "speed unknown"
            local yaw = began.facing and ("%.1f deg"):format(math.deg(began.facing)%360) or "facing unknown"
            if count <= 15 then
                print(("%d   %.2f s   %s   %s   airborne ~%.3f s"):format(
                    count,began.t,speed,yaw,f.t-began.t))
            end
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
    if cmd == "check" then status(sample(0)) return end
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
    local first = sample(0)
    status(first)
    if first.air == nil and not first.speed and not first.facing and not first.x then
        print("No player movement data available in this instance.")
        return
    end
    start,last = clock(),0
    active = {first,label=label ~= "" and label:sub(1,24) or "attempt",build=select(2,GetBuildInfo())}
    timer:Show()
    print("WSG log recording up to 60 seconds. Use /wsglog stop after landing.")
end
