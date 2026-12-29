-- Private movement recordings, keyed by chapter time so reordering the
-- built-in drills can't attach a recording to another guide.
if not CenturionWarsongGhost or select(2, GetBuildInfo()) ~= "12343" then return end

local Takes = { limit = 60 }
CenturionWarsongTakes = Takes
local function has(mask, bit) return mask % (bit*2) >= bit end
local controls = {"Forward","Back","Strafe L","Strafe R","Turn L","Turn R"}

function Takes.input(mask)
    local text = ""
    for i,action in ipairs(controls) do
        if has(mask,2^(i-1)) then text = text..action.." " end
    end
    if has(mask,64) then text = text.."Walk" end
    return text
end

-- Sample layout follows WarsongGhost.cpp. The low byte describes the
-- current controls, walk and airborne state. Bit 8 identifies an accepted
-- jump and preserves its exact launch transform between render frames.
local function append(take,t,x,y,z,yaw,speed,mask)
    local previous = take[#take]
    if previous then
        if t < previous.t or (x-previous[1])^2+(y-previous[2])^2+(z-previous[3])^2 > 12^2 then
            return false -- discontinuity, e.g. a respawn
        end
        if take.time and mask == previous.mask and t-previous.t < 0.015 then return true end
    end
    local frame = {x,y,z,yaw=yaw,speed=speed,mask=mask,t=t}
    take[#take+1] = frame
    if has(mask,256) then
        take.jumps[#take.jumps+1] = #take
    elseif previous and has(previous.mask,128) and not has(mask,128) then
        frame.landed = true
    end
    return true
end

-- Treat received frames as data, using the same continuity and jump
-- bookkeeping as a local recording. Allow the surrounding map margins.
function Takes.receiveFrame(take,t,x,y,z,yaw,speed,mask)
    if #take >= 4200 or t < 0 or t > Takes.limit+1 or (#take == 0 and t ~= 0)
        or x < 500 or x > 2000 or y < 800 or y > 2100 or z < 0 or z > 800
        or math.abs(yaw) > 7 or math.abs(speed) > 100 or mask < 0 or mask >= 512 then
        return false
    end
    return append(take,t,x,y,z,yaw,speed,mask)
end

function Takes.begin()
    local take = {jumps={},time=0}
    local x,y,z,yaw,speed,mask = CenturionWarsongGhost("record")
    if not x then return end
    append(take,0,x,y,z,yaw,speed,mask)
    return take
end

function Takes.sample(take,dt)
    local x,y,z,yaw,speed,mask,jx,jy,jz,jyaw,jspeed,jmask,age = CenturionWarsongGhost("sample")
    if not x then return "left" end
    local t = take.time + dt
    if jx then
        local launch = math.max(take.time,t-age/1000)
        if not append(take,launch,jx,jy,jz,jyaw,jspeed,jmask+256) then return "break" end
    end
    take.time = t
    if not append(take,t,x,y,z,yaw,speed,mask) then return "break" end
    if t >= Takes.limit or #take >= 4200 then return "limit" end
end

function Takes.ready(take)
    if #take < 2 or #take.jumps == 0 then return false end
    local first = take[take.jumps[1]]
    local last = take[#take]
    -- Keep up to one second before the first action and after the last.
    local start,finish = first.t,take[take.jumps[#take.jumps]].t
    for _,f in ipairs(take) do
        if f.speed > 0.01 or has(f.mask,128) or f.landed then
            start,finish = math.min(start,f.t),math.max(finish,f.t)
        end
    end
    take.start = math.max(0,start-1)
    take.finish = math.min(last.t,finish+1)
    return last.t > first.t
end

-- Store only numbers in a compact, versioned string. Do not evaluate
-- recordings as Lua or persist any playback state.
function Takes.save(key,take)
    local rows = {}
    for i,f in ipairs(take) do
        rows[i] = ("%.6f,%.6f,%.6f,%.6f,%.7f,%.3f,%d;"):format(
            f.t,f[1],f[2],f[3],f.yaw,f.speed,f.mask)
    end
    if type(CENTURION_WarsongTakes) ~= "table" then CENTURION_WarsongTakes = {} end
    CENTURION_WarsongTakes[key] = "1|"..table.concat(rows)
end

function Takes.load(key)
    local data = type(CENTURION_WarsongTakes) == "table" and CENTURION_WarsongTakes[key]
    if type(data) ~= "string" or #data > 400000 or data:sub(1,2) ~= "1|" then return end
    local take = {jumps={}} -- already sampled, retain every saved frame
    for row in data:sub(3):gmatch("([^;]+);") do
        local f = {}
        for field in row:gmatch("[^,]+") do
            local v = tonumber(field)
            if not v or not (math.abs(v) < 100000) or #f == 7 then return end
            f[#f+1] = v
        end
        if #f ~= 7 or f[1] < 0 or f[1] > Takes.limit+1 or math.abs(f[5]) > 7
            or f[7] < 0 or f[7] >= 512 or #take >= 4200 then return end
        if not append(take,f[1],f[2],f[3],f[4],f[5],f[6],f[7]) then return end
    end
    if Takes.ready(take) then return take end
end

function Takes.window(take,step)
    if not step then return take.start,take.finish end
    local i = take.jumps[step]
    local first = math.max(take.start,take[i].t-0.6)
    if step > 1 then first = math.max(first,take[take.jumps[step-1]].t+0.001) end
    local last = take.jumps[step+1]
    local finish = last and take[last].t-0.001 or take.finish
    for j = i+1,(last or #take) do
        if take[j].landed then finish = math.min(finish,take[j].t+0.35) break end
    end
    return first,finish
end

-- Interpolate between actual samples, including wall contacts and slides.
-- Never fit a new ballistic arc or apply input to the player.
function Takes.pose(take,t,step)
    local lo,hi = 1,#take
    while lo < hi do
        local mid = math.ceil((lo+hi)/2)
        if take[mid].t <= t then lo = mid else hi = mid-1 end
    end
    local a,b = take[lo],take[lo+1]
    local u = b and math.max(0,(t-a.t)/(b.t-a.t)) or 0
    b = b or a
    local yaw = a.yaw + ((b.yaw-a.yaw+math.pi)%(2*math.pi)-math.pi)*u
    local jumps = take.jumps
    local current = step or 1
    if not step then
        while current < #jumps and jumps[current+1] <= lo do current = current+1 end
        if current < #jumps and not has(a.mask,128) and t > take[jumps[current]].t+0.2 then
            current = current+1
        end
    end
    local launch = take[jumps[current]]
    local age = t-launch.t
    local anim = 1
    if age >= 0 and age < 0.14 then anim = 3
    elseif has(a.mask,128) then anim = age >= 0 and age < 0.6 and 4 or 5
    elseif a.landed then anim = 6
    elseif a.speed > 0.01 then anim = has(a.mask,64) and 7 or 2 end
    return a[1]+(b[1]-a[1])*u,a[2]+(b[2]-a[2])*u,a[3]+(b[3]-a[3])*u,
        yaw%(2*math.pi),anim,current,launch,a
end
