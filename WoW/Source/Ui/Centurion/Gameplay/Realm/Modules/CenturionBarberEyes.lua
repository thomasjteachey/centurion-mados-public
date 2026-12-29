-- Blizzard_BarbershopUI loads on demand. Its price and reset code only
-- checks the four original selectors, so include the eye preview here.
local function Paint(tile, rgb, other, selected)
    tile.edge:SetTexture(1, 0.84, 0.42, selected and 1 or 0.22)
    local function Color(tex, value)
        tex:SetTexture(math.floor(value / 65536) / 255, math.floor(value / 256) % 256 / 255, value % 256 / 255, 1)
    end
    Color(tile.left, rgb)
    Color(tile.right, other)
end

local function Tile(parent, size)
    local tile = CreateFrame("Button", nil, parent)
    tile:SetSize(size, size)
    tile.edge = tile:CreateTexture(nil, "BACKGROUND")
    tile.edge:SetAllPoints()
    for _, side in ipairs({"LEFT", "RIGHT"}) do
        local tex = tile:CreateTexture(nil, "ARTWORK")
        tex:SetSize(size / 2 - 2, size - 4)
        tex:SetPoint(side, side == "LEFT" and 2 or -2, 0)
        if side == "LEFT" then tile.left = tex else tile.right = tex end
    end
    local hover = tile:CreateTexture(nil, "HIGHLIGHT")
    hover:SetAllPoints()
    hover:SetTexture(1, 1, 1, 0.25)
    return tile
end

local function Install()
    if not BarberShopFrame or not BarberShop_UpdateCost or not GetBarberEyeColor then return false end
    local panel = CreateFrame("Frame", "CenturionBarberEyeColor", BarberShopFrame)
    panel:SetWidth(240)
    panel:SetPoint("TOP", BarberShopFrame, "BOTTOM", 0, 0)
    local bg = panel:CreateTexture(nil, "BACKGROUND")
    bg:SetAllPoints()
    bg:SetTexture(0.04, 0.03, 0.02, 0.92)
    local title = panel:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    title:SetPoint("TOP", 0, -8)
    local tiles = {}
    local function Refresh()
        local current, count, _, _, unchanged = GetBarberEyeColor()
        if not current then panel:Hide() return end
        panel:Show()
        title:SetFormattedText("Eye Color %d/%d", current, count)
        panel:SetHeight(34 + 28 * math.ceil(count / 8))
        for i = 1, math.max(count, #tiles) do
            if i > count then
                tiles[i]:Hide()
            else
                if not tiles[i] then
                    local tile = Tile(panel, 26)
                    tile:SetPoint("TOPLEFT", panel, "TOPLEFT", 9 + 28 * ((i-1) % 8), -26 - 28 * math.floor((i-1) / 8))
                    tile:SetID(i)
                    tile:SetScript("OnClick", function(self)
                        SetNextBarberShopStyle(5, false, self:GetID())
                        BarberShop_UpdateCost()
                    end)
                    tiles[i] = tile
                end
                local _, _, first, second = GetBarberEyeColor(i)
                Paint(tiles[i], first, second, current == i)
                tiles[i]:Show()
            end
        end
        if not unchanged then
            BarberShopFrameOkayButton:Enable()
            BarberShopFrameResetButton:Enable()
        end
    end
    hooksecurefunc("BarberShop_UpdateCost", Refresh)
    BarberShopFrame:HookScript("OnShow", Refresh)
    Refresh()
    return true
end
if not Install() then
    local listener = CreateFrame("Frame")
    listener:RegisterEvent("ADDON_LOADED")
    listener:SetScript("OnEvent", function(self, _, name)
        if string.lower(name) == "blizzard_barbershopui" and Install() then self:UnregisterAllEvents() end
    end)
end
