-- The stat changes under the equipped item are the client's own (CGItemStatsSummary in Tooltip.cpp): it knows random and
-- Wildforged gear and the classic equip spells, so nothing is read out of the text here any more.
FERAL_DRUID_ITEM_AP = ""

-- blank the "Attack Power in Forms" line of the compare tooltips
local function HideFeralAPLine(tip)
  -- Eternity's items have it as a stat of their own
  if CENTURION_FOREVER_ITEM_STATS or not tip or not tip:IsShown() then return end

  local name = tip:GetName()
  for i = 1, tip:NumLines() do
    local left, right = _G[name.."TextLeft"..i], _G[name.."TextRight"..i]
    local text = left and left:GetText()
    if text and text:lower():find("attack power in forms", 1, true) then
      left:SetText("")
      if right then right:SetText("") end
    end
  end
end

local function HideFeralAPLines()
  HideFeralAPLine(ShoppingTooltip1)
  HideFeralAPLine(ShoppingTooltip2)
end

GameTooltip:HookScript("OnTooltipSetItem", HideFeralAPLines)
hooksecurefunc("GameTooltip_ShowCompareItem", HideFeralAPLines)


-- Make artifact-quality item names red, and green lines pink

-- Make artifact-quality item names red,
-- green lines #ffadce, and white lines very light pink.

local function Centurion_RecolorArtifactItem(tip)
    if not tip or not tip:IsShown() then return end

    local _, link = tip:GetItem()
    if not link then return end

    -- artifact only
    local _, _, quality = GetItemInfo(link)
    if not quality or quality ~= 6 then
        return
    end

    local name = tip:GetName()
    if not name then return end

    ------------------------------------------------
    -- 1) NAME LINE → RED
    ------------------------------------------------
    local fsName = _G[name.."TextLeft1"]
    if fsName then
        local text = fsName:GetText()
        if text and text ~= "" then
            text = text:gsub("|c%x%x%x%x%x%x%x%x",""):gsub("|r","")
            fsName:SetText("|cffff0000"..text.."|r")  -- pure red
        end
    end

    ------------------------------------------------
    -- 2) OTHER LINES
    --    - green-ish → #ffadce
    --    - white-ish → very light pink
    ------------------------------------------------
    local numLines = tip:NumLines()
    for i = 2, numLines do
        local fs = _G[name.."TextLeft"..i]
        if fs then
            local r, g, b = fs:GetTextColor()
            if r and g and b then
                local text = fs:GetText()
                if text and text ~= "" then
                    text = text:gsub("|c%x%x%x%x%x%x%x%x",""):gsub("|r","")

                    -- GREEN-ISH (Equip: bonuses etc.) → #ffadce
                    if r < 0.3 and g > 0.7 and b < 0.3 then
                        fs:SetText("|cffffadce"..text.."|r")  -- <= your pink
                    end
                end
            end
        end
    end
end

local function Centurion_SetArtifactQualityColor()
    local r, g, b = 1, 0, 0   -- pure red

    if ITEM_QUALITY_COLORS and ITEM_QUALITY_COLORS[6] then
        local c = ITEM_QUALITY_COLORS[6]
        c.r, c.g, c.b = r, g, b
        c.hex = "|cffff0000"
    end

    -- some UIs / older clients also use ITEM_RARITY_COLORS
    if ITEM_RARITY_COLORS and ITEM_RARITY_COLORS[6] then
        local c = ITEM_RARITY_COLORS[6]
        c.r, c.g, c.b = r, g, b
        c.hex = "|cffff0000"
    end
end

local function HookTooltip(tip)
    if tip and not tip.CenturionArtifactHooked then
        tip:HookScript("OnTooltipSetItem", Centurion_RecolorArtifactItem)
        tip.CenturionArtifactHooked = true
    end
end

local f = CreateFrame("Frame")
f:RegisterEvent("PLAYER_LOGIN")
f:SetScript("OnEvent", function()
    HookTooltip(GameTooltip)
    HookTooltip(ShoppingTooltip1)
    HookTooltip(ShoppingTooltip2)
    HookTooltip(ItemRefTooltip)
    HookTooltip(ItemRefShoppingTooltip1)
    HookTooltip(ItemRefShoppingTooltip2)
    Centurion_SetArtifactQualityColor()
end)
