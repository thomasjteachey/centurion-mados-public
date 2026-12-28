-- Private, visual-only drills on Eternity's PVPZone03. Coordinates are the
-- feet of the runner, measured on the collision mesh, in world yards.
local ghost = CenturionWarsongGhost
if not ghost or select(2, GetBuildInfo()) ~= "12343" then return end

-- Former drill 11. The opening gap is a simulated line, not a recorded
-- completion. The first two points are the approach and takeoff.
local route = {
    hint = "Walk to the lip. Jump across at 130% run speed, then walk for each uphill hop.",
    setup = 4,
    cues = { "130% across", "Walk uphill", "Straight up", "Over the seam",
        "Right shelf", "Cliff edge", "Turn left", "Lip", "GY path" },
    {1403.6178, 1509.8475, 332.1251}, {1403.98000, 1508.60000, 333.50800},
    {1400.05637, 1508.21274, 335.14421}, {1400.39392, 1506.86250, 336.58372},
    {1400.46302, 1505.48050, 338.03210}, {1399.65405, 1504.32481, 339.45001},
    {1398.60923, 1503.43672, 340.91173}, {1397.65504, 1502.48253, 342.39564},
    {1398.38889, 1501.09791, 343.59254}, {1399.55239, 1500.19038, 344.92789},
    {1401.16734, 1499.67359, 345.88657},
}
-- CMovementShared::Jump and the normal falling integrator.
local launch, gravity = 7.9555473, 19.291105
local stand, takeoff, air, land, walk = 1, 3, 4, 6, 7
local function heading(a, b)
    return math.atan2(b[2]-a[2], b[1]-a[1])
end
local function lerp(a, b, t) return a + (b-a)*t end
local function turn(a, b, t)
    local delta = (b-a+math.pi) % (2*math.pi) - math.pi
    return a + delta*t*t*(3-2*t)
end

local dx, dy = route[2][1]-route[1][1], route[2][2]-route[1][2]
route.walkTime = math.sqrt(dx*dx+dy*dy) / 2.5
route.readyTime = 2 + route.walkTime + route.setup
route.duration = route.readyTime
for i = 2, #route-1 do
    local a, b = route[i], route[i+1]
    a.flight = (launch + math.sqrt(launch*launch - 2*gravity*(b[3]-a[3]))) / gravity
    route.duration = route.duration + a.flight + (i == #route-1 and 1.8 or 1.35)
end

local function pose(t)
    local start, jump = route[1], route[2]
    local facing = heading(start, jump)
    if t < 2 then
        return start[1], start[2], start[3], facing, stand, 1, "Ready  "..math.ceil(2-t),
            math.min(1, t*4), t/route.readyTime
    end
    t = t-2
    if t < route.walkTime then
        local u = t/route.walkTime
        return lerp(start[1],jump[1],u), lerp(start[2],jump[2],u), lerp(start[3],jump[3],u),
            facing, walk, 1, "Walk", 1, (2+t)/route.readyTime
    end
    t = t-route.walkTime
    if t < route.setup then
        facing = turn(facing, heading(jump,route[3]), math.min(1,t/0.65))
        return jump[1],jump[2],jump[3],facing,stand,1,"Aim  "..math.ceil(route.setup-t),
            1, (2+route.walkTime+t)/route.readyTime
    end
    t = t-route.setup
    for i = 2, #route-1 do
        local a, b, nextPoint = route[i], route[i+1], route[i+2]
        facing = heading(a,b)
        if t < a.flight then
            local u = t/a.flight
            local anim = t < 0.15 and takeoff or air
            return lerp(a[1],b[1],u), lerp(a[2],b[2],u), a[3]+t*(launch-0.5*gravity*t),
                facing, anim, i-1, t < 0.32 and "JUMP" or "In air", 1, 1
        end
        t = t-a.flight
        if not nextPoint or t < 1.35 then
            local action = nextPoint and "Turn" or "Finish"
            local alpha = nextPoint and 1 or math.min(1, (1.8-t)*3)
            if nextPoint and t > 0.25 then
                facing = turn(facing, heading(b,nextPoint), math.min(1,(t-0.25)/0.55))
                if t > 0.8 then action = "Ready" end
            end
            return b[1], b[2], b[3], facing, t < 0.25 and land or stand,
                nextPoint and t > 0.25 and i or i-1, t < 0.25 and "Land" or action, alpha,
                nextPoint and t/1.35 or 0
        end
        t = t-1.35
    end
end

local panel = CreateFrame("Frame", "CenturionWarsongPractice", UIParent)
panel:Hide()
panel:SetSize(390, 126)
panel:SetPoint("TOP", UIParent, "TOP", 0, -135)
panel:SetMovable(true)
panel:SetClampedToScreen(true)
panel:EnableMouse(true)
panel:RegisterForDrag("LeftButton")
panel:SetScript("OnDragStart", panel.StartMoving)
panel:SetScript("OnDragStop", panel.StopMovingOrSizing)
panel:SetBackdrop({ bgFile="Interface\\Buttons\\WHITE8X8", edgeFile="Interface\\Tooltips\\UI-Tooltip-Border", edgeSize=12 })
panel:SetBackdropColor(0.025,0.06,0.10,0.93)
panel:SetBackdropBorderColor(0.28,0.72,0.86,0.95)

local function label(font, y)
    local text = panel:CreateFontString(nil, "OVERLAY", font)
    text:SetPoint("TOP", 0, y)
    text:SetWidth(366)
    return text
end
local title = label("GameFontNormal", -10)
local cue = label("GameFontHighlightLarge", -30)
local hint = label("GameFontHighlightSmall", -56)
local bar = CreateFrame("StatusBar", nil, panel)
bar:SetPoint("TOP", 0, -84)
bar:SetSize(354, 3)
bar:SetStatusBarTexture("Interface\\Buttons\\WHITE8X8")
bar:SetStatusBarColor(0.28,0.85,1)
bar:SetMinMaxValues(0,1)

local elapsed, speed, nearby = 0, 1, false
title:SetText("WARSONG   Alliance GY gap   (experimental)")
local function stop()
    panel:Hide()
    ghost(false)
    elapsed = 0
end
local function button(x, width, text, click)
    local b = CreateFrame("Button", nil, panel, "UIPanelButtonTemplate")
    b:SetPoint("BOTTOMLEFT", x, 9)
    b:SetSize(width, 22)
    b:SetText(text)
    b:SetScript("OnClick", click)
end
button(43, 100, "Restart", function() elapsed = 0 end)
button(145, 100, "Slow", function(self)
    speed = speed == 1 and 0.5 or 1
    self:SetText(speed == 1 and "Slow" or "Normal")
end)
button(247, 100, "Stop", stop)

local function distance2(p,x,y,z)
    return (p[1]-x)^2 + (p[2]-y)^2 + (p[3]-z)^2
end
local directions = {"ahead","front left","left","back left","behind","back right","right","front right"}
local function bearing(start, x, y, z, yaw, distance)
    local angle = math.atan2(start[2]-y,start[1]-x) - yaw
    local direction = directions[math.floor(angle*4/math.pi+0.5)%8+1]
    local vertical = start[3]-z
    local level = math.abs(vertical) > 3 and (vertical > 0 and " above" or " below") or ""
    return ("Start  %d yd %s%s"):format(distance,direction,level)
end

panel:SetScript("OnUpdate", function(_, dt)
    local x,y,z,yaw,radius,runSpeed = ghost()
    if not x then stop() return end
    local start = route[1]
    local distance = math.sqrt(distance2(start,x,y,z))
    if distance > 35 then
        if nearby then ghost(false) end
        nearby, elapsed = false, 0
        cue:SetText(bearing(start,x,y,z,yaw,distance))
        hint:SetText(route.hint)
        bar:SetValue(0)
        return
    end

    nearby = true
    local px,py,pz,facing,anim,step,action,alpha,progress = pose(elapsed)
    if not ghost(px,py,pz,facing,anim, speed, alpha*0.64) then
        cue:SetText("Waiting for your character model")
        return
    end
    local color = action == "JUMP" and "|cffffd45c" or "|cff68eaff"
    cue:SetText(("%s%s|r   %d/%d   %s"):format(color,action,step,#route.cues,route.cues[step]))
    -- Fill to the takeoff instant so the player can anticipate the jump.
    bar:SetValue(progress)
    if distance2(route[2],x,y,z) < 4 then
        local delta = (heading(route[2],route[3])-yaw+math.pi) % (2*math.pi) - math.pi
        local offset = math.sqrt(distance2(route[2],x,y,z))
        local setup = "Jump at 130% run speed, then walk."
        if radius and radius > 0.221 then
            setup = ("|cffffb050Radius %.3f yd exceeds the tested 0.221 yd.|r"):format(radius)
        elseif runSpeed and math.abs(runSpeed-9.1) > 0.01 then
            setup = ("|cffffb050Run speed %.1f%%. The ghost uses 130%%.|r"):format(runSpeed*100/7)
        end
        hint:SetText(("Takeoff %.3f yd away. Turn %s %.2f degrees.\n%s"):format(
            offset, delta > 0 and "left" or "right", math.abs(delta)*180/math.pi, setup))
    elseif distance > 3 then
        hint:SetText(bearing(start,x,y,z,yaw,distance).."   /   "..route.hint)
    else
        hint:SetText(route.hint)
    end
    elapsed = (elapsed+dt*speed)%route.duration
end)
panel:RegisterEvent("PLAYER_LEAVING_WORLD")
panel:SetScript("OnEvent", stop)

SLASH_CENTURIONWARSONGJUMP1 = "/wsgjump"
SlashCmdList.CENTURIONWARSONGJUMP = function(msg)
    local cmd = msg:lower():match("^%s*(.-)%s*$")
    if cmd == "off" or cmd == "stop" then stop() return end
    if cmd ~= "" and cmd ~= "11" and cmd ~= "agy2" and cmd ~= "agy" and cmd ~= "gy" then
        print("/wsgjump for the experimental Alliance GY gap, /wsgjump off to stop.")
        return
    end
    if not ghost() then
        print("Join Warsong Gulch on Eternity to practice jumps.")
        return
    end
    ghost(false)
    nearby, elapsed = false, 0
    hint:SetText(route.hint)
    panel:Show()
end
