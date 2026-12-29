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

-- The coach only needs IsFalling. Poll every rendered frame so a short
-- contact between two recorder samples can still produce a cue.
local hud, coach
local colors = {
    ready={0.65,0.77,0.89}, air={0.32,0.79,1},
    soon={1,0.77,0.20}, land={0.34,1,0.62}, lost={1,0.52,0.43}
}
local function makeHUD()
    local frame = CreateFrame("Frame",nil,UIParent)
    frame:SetSize(286,62)
    frame:SetPoint("CENTER",UIParent,"CENTER",0,-155)
    local bg = frame:CreateTexture(nil,"BACKGROUND")
    bg:SetAllPoints(frame)
    bg:SetColorTexture(0.025,0.04,0.07,0.86)
    local bar = frame:CreateTexture(nil,"ARTWORK")
    bar:SetPoint("BOTTOMLEFT",frame,"BOTTOMLEFT",0,0)
    local title = frame:CreateFontString(nil,"OVERLAY","GameFontNormalLarge")
    title:SetPoint("TOP",frame,"TOP",0,-7)
    local note = frame:CreateFontString(nil,"OVERLAY","GameFontHighlightSmall")
    note:SetPoint("BOTTOM",frame,"BOTTOM",0,11)
    function frame:Draw(state,text,detail,fraction)
        local rgb = colors[state]
        title:SetTextColor(unpack(rgb))
        title:SetText(text)
        note:SetText(detail)
        bar:SetColorTexture(unpack(rgb))
        bar:SetSize(math.max(1,286*math.min(1,fraction or 1)),4)
    end
    return frame
end

local function ms(seconds)
    return math.floor(seconds*1000+0.5)
end

-- One optional UI click per hop. A marked time is just a reference for
-- repeating the same hop. It never counts as observed ground contact.
local function click(c)
    if c.cued then return end
    c.cued = true
    if c.sound then PlaySound(SOUNDKIT.IG_MAINMENU_OPTION_CHECKBOX_ON) end
end

local function updateCoach()
    local c = coach
    local now = clock()
    local air = read(IsFalling,"boolean")
    if air == nil then
        if c.unavailable then return end
        c.unavailable = true
        c.previous,c.launch,c.landed,c.gap = nil,nil,nil,nil
        hud:Draw("lost","Timing unavailable","Waiting for airborne data")
        return
    end
    c.unavailable = nil
    if air == false and c.previous == false and c.idle then return end
    c.idle = false
    if air and c.previous == false then
        c.launch,c.cued = now,false
        c.gap = c.landed and ms(now-c.landed)
    elseif not air and c.previous and c.launch then
        c.duration,c.landed,c.launch = ms(now-c.launch),now,nil
        click(c)
    end
    c.previous = air

    local detail = c.gap and ("Ground gap  %d ms"):format(c.gap) or "First hop"
    if c.target then detail = detail.."    /    Target  "..c.target.." ms" end
    if c.launch then
        local elapsed = ms(now-c.launch)
        if c.target and elapsed >= c.target-120 then
            click(c)
            local left = c.target-elapsed
            local text = left > 0 and ("Get ready   ~%d ms"):format(left) or "Still airborne"
            hud:Draw("soon",text,detail,elapsed/c.target)
        else
            hud:Draw("air","Airborne   "..elapsed.." ms",detail,c.target and elapsed/c.target)
        end
    elseif air then
        hud:Draw("air","Already airborne","Timing starts on the next hop")
    elseif c.landed then
        local ground = ms(now-c.landed)
        if ground < 500 then
            hud:Draw("land","Landed   +"..ground.." ms","Air time  "..c.duration.." ms",1-ground/500)
        else
            c.idle = true
            hud:Draw("ready","Last air   "..c.duration.." ms",detail)
        end
    else
        c.idle = true
        hud:Draw("ready","Ready to hop",c.target and ("Target  "..c.target.." ms") or "Jump to start timing")
    end
end

local function stopCoach()
    if hud then hud:Hide() end
    coach = nil
end

local function coachCommand(cmd,label)
    if cmd == "coach" then
        if coach then stopCoach() print("WSG coach off.") return end
        hud = hud or makeHUD()
        coach = {}
        hud:SetScript("OnUpdate",updateCoach)
        hud:Show()
        updateCoach()
        print("WSG coach on. /wsglog mark uses your last air time. /wsglog sound toggles clicks. /wsglog coach to hide.")
    elseif not coach then
        print("Turn on /wsglog coach first.")
    elseif cmd == "sound" then
        if not (PlaySound and SOUNDKIT and SOUNDKIT.IG_MAINMENU_OPTION_CHECKBOX_ON) then
            print("UI click unavailable. Visual cues are still on.")
            return
        end
        coach.sound = not coach.sound
        print(coach.sound and "Click on landing, or 120 ms before a set target." or "WSG coach clicks off.")
    elseif cmd == "clear" then
        coach.target,coach.idle = nil,false
        print("WSG air time target cleared.")
    else
        local target = coach.duration
        if cmd == "target" then target = tonumber(label:match("^(%d+)$") or "") end
        if not target or target < 150 or target > 3000 then
            print("Mark a completed hop or use /wsglog target with 150 to 3000 milliseconds.")
            return
        end
        coach.target,coach.idle = target,false
        print("Air time target "..target.." ms. Amber is an estimate. Green means airborne ended.")
    end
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
timer:SetScript("OnEvent",function() stopCoach() finish() end)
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
    if cmd == "coach" or cmd == "mark" or cmd == "target" or cmd == "clear" or cmd == "sound" then
        coachCommand(cmd,label)
        return
    end
    if cmd == "check" then check() return end
    if cmd == "stop" then finish() return end
    if cmd == "discard" then active=nil timer:Hide() print("WSG log stopped without saving.") return end
    if cmd == "last" then
        local take = WarsongJumpLogDB and WarsongJumpLogDB[#WarsongJumpLogDB]
        if take then report(take) else print("No saved attempts.") end
        return
    end
    if cmd ~= "start" then
        print("/wsglog coach, mark, target <ms>, clear, sound, check, start agy6, stop, discard or last")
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
