-- Private, visual-only drills on Eternity's PVPZone03. Coordinates are the
-- feet of the runner, measured on the collision mesh, in world yards.
local ghost = CenturionWarsongGhost
if not ghost or select(2, GetBuildInfo()) ~= "12343" then return end

-- First point = start of run, second = takeoff, then one point per landing.
-- Each landing is a full stop so the next jump can be practiced separately.
local drills = {
    {
        name = "Horde wagon", hint = "Run at the outer barrel. Stop on top, then aim at the crates.",
        cues = { "Outer barrel", "Stacked crates" },
        {1057.750, 1429.200, 338.698}, {1057.750, 1426.800, 338.894},
        {1057.750, 1423.594, 340.515}, {1056.393, 1420.201, 342.042},
    },
    {
        name = "Crate to fence", hint = "160% speed required. Jump from the far edge of the top crate.",
        speed = 11.2, cues = { "Fence rail" },
        {1056.390, 1420.426, 342.042}, {1057.050, 1420.070, 342.042},
        {1064.510, 1416.041, 342.538},
    },
    {
        name = "Alliance roof", hint = "Use the outer lip, turn back across the roof, then take the inside corner.",
        cues = { "Outer lip", "Roof deck", "Inside corner" },
        {1538.000, 1502.650, 371.743}, {1538.000, 1504.450, 371.743},
        {1538.000, 1509.616, 372.367}, {1534.103, 1504.687, 371.740},
        {1537.753, 1501.047, 372.362},
    },
    {
        name = "Horde roof", hint = "Aim across the balcony corner. Stop there before jumping into the flag room.",
        cues = { "Balcony", "Flag room" },
        {939.000, 1457.400, 367.289}, {935.000, 1456.000, 367.289},
        {924.607, 1452.363, 355.945}, {923.025, 1441.813, 345.672},
    },
    {
        name = "Horde GY fence", gy = true,
        hint = "Start beside the tunnel end of the fence. Stop on each spike, then turn back onto the rail.",
        cues = { "Low spike", "Outer spike", "Fence rail", "Field" },
        {1055.451, 1400.205, 338.740}, {1056.400, 1400.800, 338.430},
        {1059.275, 1402.603, 340.020}, {1062.860, 1402.603, 341.564},
        {1060.862, 1407.043, 342.431}, {1071.693, 1399.786, 323.789},
    },
    {
        name = "Horde GY crates", gy = true,
        hint = "Jump diagonally off the lip. Land between the broken crates and turn back toward the slope.",
        cues = { "Crate gap", "Lower slope" },
        {1062.594, 1383.243, 340.760}, {1064.000, 1385.000, 340.209},
        {1071.734, 1394.667, 324.108}, {1068.196, 1393.076, 325.555},
    },
    {
        name = "Alliance GY stone", gy = true,
        hint = "Hop onto the low runestone, turn toward midfield and jump from the lip.",
        cues = { "Runestone", "Cliff lip", "Field" },
        {1403.775, 1566.446, 343.262}, {1404.000, 1566.000, 343.219},
        {1406.008, 1562.023, 344.375}, {1399.557, 1563.636, 343.228},
        {1385.719, 1563.636, 321.261},
    },
    {
        name = "Alliance GY ledges", gy = true,
        hint = "Start below the cliff on the tunnel side. Catch the first ledge, then angle back toward the tunnel.",
        cues = { "Low ledge", "Side ledge" },
        {1394.550, 1531.800, 323.165}, {1395.800, 1531.800, 323.029},
        {1400.309, 1531.800, 324.151}, {1397.643, 1527.601, 324.934},
    },
    -- Uphill sections only. Both end below the resurrection platform.
    {
        name = "Alliance GY uphill", uphill = "agy", gy = true, speed = 2.5,
        hint = "Toggle walk. Three hops up the tunnel side, then two to the right. /wsgjump agy2 for the gap.",
        cues = { "First foothold", "Angle left", "Corner", "Turn right", "Upper foothold" },
        {1398.1794, 1513.3216, 325.284}, {1399.0000, 1513.1000, 325.909},
        {1400.4576, 1512.7065, 327.1956}, {1401.8795, 1513.2041, 328.4871},
        {1403.4600, 1512.8880, 329.6068}, {1403.6178, 1511.3100, 330.7720},
        {1403.6178, 1509.8475, 332.1251},
    },
    {
        name = "Horde GY uphill", uphill = "hgy", gy = true,
        hint = "Run and jump onto the broken crate rim. Angle left to the bank, then up the slope. Ends below GY.",
        cues = { "Broken crate rim", "Left bank", "Slope" },
        {1076.6395, 1397.5000, 323.247}, {1075.3895, 1397.5000, 323.599},
        {1072.0007, 1397.5000, 325.1898}, {1066.9631, 1394.7293, 325.2173},
        {1067.4016, 1392.2519, 326.8306, rising = true},
    },
    -- Optional continuation from the last Alliance foothold. The cross-gap
    -- jump fits a 0.21 yd collision radius at 9.1 yd/s. Keep it opt-in.
    {
        name = "Alliance GY gap (expert)", expert = true, speed = 2.5, setup = 4,
        hint = "Female Human or Undead. Walk to the edge, turn, jump at 130% speed, then toggle walk again.",
        cues = { "130% across", "Walk uphill", "Straight up", "Over the seam",
            "Right shelf", "Cliff edge", "Turn left", "Lip", "GY path" },
        {1403.6178, 1509.8475, 332.1251}, {1403.98000, 1508.60000, 333.50800},
        {1400.05637, 1508.21274, 335.14421}, {1400.39392, 1506.86250, 336.58372},
        {1400.46302, 1505.48050, 338.03210}, {1399.65405, 1504.32481, 339.45001},
        {1398.60923, 1503.43672, 340.91173}, {1397.65504, 1502.48253, 342.39564},
        {1398.38889, 1501.09791, 343.59254}, {1399.55239, 1500.19038, 344.92789},
        {1401.16734, 1499.67359, 345.88657},
    },
}

-- CMovementShared::Jump and the normal falling integrator. A steep bank
-- can intercept the runner before the apex (TryFallingDown).
local launch, gravity = 7.9555473, 19.291105
local stand, run, takeoff, air, fall, land, walk = 1, 2, 3, 4, 5, 6, 7
local function heading(a, b)
    return math.atan2(b[2]-a[2], b[1]-a[1])
end
local function lerp(a, b, t) return a + (b-a)*t end
local function turn(a, b, t)
    local delta = (b-a+math.pi) % (2*math.pi) - math.pi
    return a + delta*t*t*(3-2*t)
end

for _, route in ipairs(drills) do
    local dx, dy = route[2][1]-route[1][1], route[2][2]-route[1][2]
    route.runTime = math.sqrt(dx*dx+dy*dy) / (route.speed or 7)
    route.readyTime = 2 + route.runTime + (route.setup or 0)
    route.duration = route.readyTime
    for i = 2, #route-1 do
        local a, b = route[i], route[i+1]
        local root = math.sqrt(launch*launch - 2*gravity*(b[3]-a[3]))
        a.flight = (launch + (b.rising and -root or root)) / gravity
        route.duration = route.duration + a.flight + (i == #route-1 and 1.8 or 1.35)
    end
end

local function pose(route, t)
    local start, jump = route[1], route[2]
    local facing = heading(start, jump)
    if t < 2 then
        return start[1], start[2], start[3], facing, stand, 1, "Ready  "..math.ceil(2-t),
            math.min(1, t*4), t/route.readyTime
    end
    t = t-2
    if t < route.runTime then
        local u = t/route.runTime
        local walking = route.speed == 2.5
        return lerp(start[1],jump[1],u), lerp(start[2],jump[2],u), lerp(start[3],jump[3],u),
            facing, walking and walk or run, 1, walking and "Walk" or "Run", 1, (2+t)/route.readyTime
    end
    t = t-route.runTime
    if route.setup then
        if t < route.setup then
            facing = turn(facing, heading(jump,route[3]), math.min(1,t/0.65))
            return jump[1],jump[2],jump[3],facing,stand,1,"Aim  "..math.ceil(route.setup-t),
                1, (2+route.runTime+t)/route.readyTime
        end
        t = t-route.setup
    end
    for i = 2, #route-1 do
        local a, b, nextPoint = route[i], route[i+1], route[i+2]
        facing = heading(a,b)
        if t < a.flight then
            local u = t/a.flight
            local anim = t < 0.15 and takeoff or (t > 0.85 and fall or air)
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

local index, elapsed, speed, nearby = 1, 0, 1, false
local function show(i)
    ghost(false)
    nearby = false
    index, elapsed = (i-1)%#drills+1, 0
    title:SetText(("WARSONG   %d/%d     %s"):format(index,#drills,drills[index].name))
    hint:SetText(drills[index].hint)
    panel:Show()
end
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
button(15, 63, "Prev", function() show(index-1) end)
button(80, 63, "Next", function() show(index+1) end)
button(145, 86, "Restart", function() elapsed = 0 end)
button(233, 76, "Slow", function(self)
    speed = speed == 1 and 0.5 or 1
    self:SetText(speed == 1 and "Slow" or "Normal")
end)
button(311, 64, "Stop", stop)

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
    local x,y,z,yaw = ghost()
    if not x then stop() return end
    local route = drills[index]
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
    local px,py,pz,facing,anim,step,action,alpha,progress = pose(route,elapsed)
    if not ghost(px,py,pz,facing,anim, speed*(anim == run and (route.speed or 7)/7 or 1), alpha*0.64) then
        cue:SetText("Waiting for your character model")
        return
    end
    local color = action == "JUMP" and "|cffffd45c" or "|cff68eaff"
    cue:SetText(("%s%s|r   %d/%d   %s"):format(color,action,step,#route.cues,route.cues[step]))
    -- Fill to the takeoff instant so the player can anticipate the jump.
    bar:SetValue(progress)
    if route.expert and distance2(route[2],x,y,z) < 4 then
        local delta = (heading(route[2],route[3])-yaw+math.pi) % (2*math.pi) - math.pi
        local offset = math.sqrt(distance2(route[2],x,y,z))
        hint:SetText(("Takeoff %.3f yd away. Turn %s %.2f degrees.\nFemale Human or Undead. Jump at 130%%, then walk."):format(
            offset, delta > 0 and "left" or "right", math.abs(delta)*180/math.pi))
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
    local x,y,z = ghost()
    if not x then
        print("Join Warsong Gulch on Eternity to practice jumps.")
        return
    end
    if cmd == "" or cmd == "gy" or cmd == "agy" or cmd == "hgy" or cmd == "agy2" or cmd == "gy all" then
        local best, nearest
        for i, route in ipairs(drills) do
            if (cmd == "" and not route.expert) or (cmd == "agy2" and route.expert) or (cmd == "gy all" and route.gy) or
                (cmd == "gy" and route.uphill) or cmd == route.uphill then
                local distance = distance2(route[1],x,y,z)
                if not nearest or distance < nearest then best, nearest = i, distance end
            end
        end
        show(best)
    elseif drills[tonumber(cmd)] then
        show(tonumber(cmd))
    else
        print(("/wsgjump for nearest, gy for uphill, agy or hgy to pick a side, agy2 for the expert gap, gy all for graveyards, 1-%d to select, off to stop."):format(#drills))
    end
end
