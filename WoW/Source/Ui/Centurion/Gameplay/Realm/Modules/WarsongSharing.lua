-- Player-to-player transfer of saved Warsong recordings. Only an explicit
-- offer and acceptance can start sending frames, always by addon whisper.
local Takes = CenturionWarsongTakes
if not Takes then return end

local Share = {}
Takes.share = Share
local prefix, chunk, maxBytes, capacity = "WSGTAKE1", 216, 150000, 20
local routes = {}
local transfer
local driver = CreateFrame("Frame")
driver:Hide()

-- Signed delta varints in a chat-safe alphabet. Match the decimal places
-- in Takes.save exactly, including the original time of every sample.
local alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
local values = {}
for i = 1,#alphabet do values[alphabet:byte(i)] = i-1 end
local scales = {1e6,1e6,1e6,1e6,1e7,1e3,1}
local function encode(take)
    local out,previous = {},{}
    for _,f in ipairs(take) do
        local row = {f.t,f[1],f[2],f[3],f.yaw,f.speed,f.mask}
        for col,v in ipairs(row) do
            local n = math.floor(v*scales[col]+0.5)
            local d = n-(previous[col] or 0)
            previous[col] = n
            local u = d < 0 and -2*d-1 or 2*d
            repeat
                local digit = u%32 + (u >= 32 and 32 or 0)
                out[#out+1] = alphabet:sub(digit+1,digit+1)
                u = math.floor(u/32)
            until u == 0
        end
    end
    return table.concat(out)
end

local function decode(data)
    if type(data) ~= "string" or #data > maxBytes then return end
    local take,previous,row = {jumps={}},{},{}
    local col,u,mul = 1,0,1
    for i = 1,#data do
        local digit = values[data:byte(i)]
        if not digit or mul > 32^6 then return end
        u = u+(digit%32)*mul
        if digit >= 32 then
            mul = mul*32
        else
            local d = u%2 == 0 and u/2 or -(u+1)/2
            previous[col] = (previous[col] or 0)+d
            row[col] = previous[col]/scales[col]
            col,u,mul = col+1,0,1
            if col == 8 then
                if not Takes.receiveFrame(take,unpack(row)) then return end
                col = 1
            end
        end
    end
    if col == 1 and mul == 1 and Takes.ready(take) then return take end
end

local function checksum(data)
    local a,b = 1,0
    for i = 1,#data do
        a = (a+data:byte(i))%65521
        b = (b+a)%65521
    end
    return b*65536+a
end

local function library()
    if type(CENTURION_WarsongShared) ~= "table" then CENTURION_WarsongShared = {} end
    return CENTURION_WarsongShared
end

function Share.bind(drills)
    for i,route in ipairs(drills) do routes[route.time] = {index=i,name=route.name} end
end

function Share.get(slot)
    local entry = library()[slot]
    local route = entry and routes[entry.key]
    local take = route and decode(entry.data)
    if take then
        take.author = entry.author
        return route.index,take
    end
end

function Share.nextSlot(slot)
    if slot and slot < #library() then return slot+1 end
    return 1
end

function Share.list()
    local entries = library()
    if #entries == 0 then print("No shared ghosts yet.") return end
    print("Use /wsgjump shared 1 to play or /wsgjump forget 1 to remove a shared ghost.")
    for i,entry in ipairs(entries) do
        local route = routes[entry.key]
        print(("%d. %s   %s"):format(i,entry.author,route and route.name or "Unknown route"))
    end
end

function Share.forget(slot)
    if not library()[slot] then print("Choose a ghost from /wsgjump list.") return end
    local removed = table.remove(library(),slot)
    print("Removed a shared ghost from "..removed.author..".")
end

local function validName(name)
    return type(name) == "string" and #name > 0 and #name <= 48 and not name:find("[^%a\128-\255]")
end
local function send(op,body)
    SendAddonMessage(prefix,op..":"..transfer.id..(body and ":"..body or ""),"WHISPER",transfer.peer)
end
local function close(message)
    transfer = nil
    driver:Hide()
    if message then print(message) end
end
local function begin(t)
    t.life,t.delay = 60,0
    transfer = t
    driver:Show()
end

function Share.offer(key,peer)
    if transfer then print("A ghost transfer is pending. Use /wsgjump cancel to stop it.") return end
    if not validName(peer) or peer:lower() == UnitName("player"):lower() then
        print("Use /wsgjump share FriendName with another character on Eternity.")
        return
    end
    local take = Takes.load(key)
    if not take or not routes[key] then print("Save your own ghost on that route first.") return end
    local data = encode(take)
    if #data > maxBytes then print("This recording is too long to send.") return end
    local id = tostring(math.floor(GetTime()*1000)%1000000000)
    begin({state="offered",peer=peer,id=id,data=data})
    send("O",("%d:%d:%.0f"):format(key,#data,checksum(data)))
    print("Offered your "..routes[key].name.." ghost to "..peer..". Waiting for acceptance.")
end

function Share.accept()
    if not transfer or transfer.state ~= "invited" then print("No pending ghost invitation.") return end
    if #library() >= capacity then
        print("Shared ghosts full. Remove one with /wsgjump forget NUMBER first.")
        return
    end
    transfer.state,transfer.parts,transfer.life = "receiving",{},30
    send("A")
    print("Receiving a ghost from "..transfer.peer..".")
end

function Share.cancel()
    if transfer then
        send("X")
        close("Ghost transfer cancelled.")
    end
end

local function receive(seq,body)
    local t = transfer
    if seq ~= #t.parts+1 or #body ~= math.min(chunk,t.size-(seq-1)*chunk) then
        close("Incomplete ghost. Ask your friend to share again.")
        return
    end
    t.parts[seq] = body
    t.life = 30
    if seq*chunk < t.size then return end
    local data = table.concat(t.parts)
    if checksum(data) ~= t.sum or not decode(data) then
        close("Invalid ghost. Nothing saved.")
        return
    end
    local entries = library()
    for i,entry in ipairs(entries) do
        if entry.author == t.peer and entry.key == t.key and entry.data == data then
            send("K")
            close("Already saved. Play with /wsgjump shared "..i)
            return
        end
    end
    table.insert(entries,1,{author=t.peer,key=t.key,data=data})
    send("K")
    close(("Saved %s's %s ghost. Play in Warsong with /wsgjump shared 1."):format(t.peer,routes[t.key].name))
end

driver:RegisterEvent("CHAT_MSG_ADDON")
driver:RegisterEvent("PLAYER_LEAVING_WORLD")
driver:SetScript("OnEvent",function(_,event,tag,msg,channel,sender)
    if event == "PLAYER_LEAVING_WORLD" then close() return end
    if tag ~= prefix or channel ~= "WHISPER" or not validName(sender)
        or type(msg) ~= "string" or #msg > 245 then return end
    if not transfer then
        local id,key,size,sum = msg:match("^O:(%d+):(%d+):(%d+):(%d+)$")
        key,size = tonumber(key),tonumber(size)
        if not id or #id > 9 or not routes[key] or size < 1 or size > maxBytes then return end
        begin({state="invited",peer=sender,id=id,key=key,size=size,sum=tonumber(sum)})
        print(("%s offers a ghost for %s. /wsgjump accept or /wsgjump decline within 60 seconds."):format(
            sender,routes[key].name))
        return
    end
    local t = transfer
    if sender:lower() ~= t.peer:lower() then return end
    if msg == "X:"..t.id then close(sender.." cancelled the ghost transfer.")
    elseif t.state == "offered" and msg == "A:"..t.id then
        t.state,t.seq,t.life = "sending",0,120
        print("Sending your ghost to "..sender..".")
    elseif t.state == "receiving" then
        local id,seq,body = msg:match("^D:(%d+):(%d+):([%w_%-]+)$")
        if id == t.id then receive(tonumber(seq),body) end
    elseif t.state == "confirming" and msg == "K:"..t.id then
        close(sender.." received your ghost.")
    end
end)

-- Pace transfers below the realm's addon limit. Never burst after a stall.
driver:SetScript("OnUpdate",function(_,dt)
    local t = transfer
    if not t then return end
    t.life = t.life-dt
    if t.life <= 0 then close("Ghost transfer timed out. Check both players are online and updated.") return end
    if t.state ~= "sending" then return end
    t.delay = t.delay-dt
    if t.delay > 0 then return end
    t.delay = 0.04
    local offset = t.seq*chunk
    t.seq = t.seq+1
    if offset+chunk >= #t.data then t.state,t.life = "confirming",30 end
    send("D",t.seq..":"..t.data:sub(offset+1,offset+chunk))
end)

local dialog = "CENTURION_SHARE_WARSONG_GHOST"
StaticPopupDialogs[dialog] = {
    text = "Share your saved %s ghost with which character?",
    button1 = "Send offer", button2 = CANCEL, hasEditBox = 1, maxLetters = 24,
    OnShow = function(self) self.editBox:SetText("") self.editBox:SetFocus() end,
    OnAccept = function(self) Share.offer(self.data,self.editBox:GetText()) end,
    EditBoxOnEnterPressed = function(self)
        local parent = self:GetParent()
        Share.offer(parent.data,self:GetText())
        parent:Hide()
    end,
    EditBoxOnEscapePressed = function(self) self:GetParent():Hide() end,
    timeout = 0, whileDead = true, hideOnEscape = true,
}

function Share.prompt(route)
    StaticPopup_Show(dialog,route.name,nil,route.time)
end
