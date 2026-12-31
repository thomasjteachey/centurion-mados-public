-- The flop key: you go limp and tumble down whatever is steep enough, until you jump. All of it is in the client
-- (Object/ObjectClient/UnitFlop.cpp); this has the key, /flop and the words.

BINDING_HEADER_CENTURIONFLOP = "Flop"
BINDING_NAME_CENTURION_FLOP = "Go limp (jump to get up)"

local REFUSED = {
    realm = "You can't flop on this realm.",
    dead = "You already flopped for good.",
    match = "You can't flop in a battleground or arena.",
    combat = "You can't flop in combat.",
    riding = "You can't flop while riding something.",
    ground = "You need solid ground to flop.",
    busy = "You are too busy to flop.",
}

local waiter = CreateFrame("Frame")
waiter:Hide()
waiter:SetScript("OnUpdate", function(self, elapsed)
    self.left = self.left - elapsed
    if CenturionFlop_IsDown() then
        local key = GetBindingKey("JUMP")
        UIErrorsFrame:AddMessage(key and format("Press %s to get up.", GetBindingText(key, "KEY_")) or "Jump to get up.", 1.0, 0.82, 0.0, 1.0)
        self:Hide()
    elseif self.left <= 0 then
        self:Hide() -- the realm said no
    end
end)

-- quiet: say nothing when it cannot be
function CenturionFlop_Key(quiet)
    if CenturionFlop_IsDown() then
        CenturionFlop()
        return
    end
    local why = CenturionFlop()
    if not why then
        waiter.left = 2
        waiter:Show()
    elseif not quiet then
        UIErrorsFrame:AddMessage(REFUSED[why] or REFUSED.busy, 1.0, 0.1, 0.1, 1.0)
    end
end

-- The emote of that name stays what it was, and now it is meant.
SLASH_CENTURIONFLOP1 = "/flop"
SlashCmdList.CENTURIONFLOP = function()
    if not CenturionFlop_IsDown() then DoEmote("FLOP") end
    CenturionFlop_Key(true)
end
