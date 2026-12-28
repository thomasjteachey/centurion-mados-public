#pragma once

namespace CenturionClient {

inline constexpr char CharacterNamesScript[] = R"lua(
-- Use the same race pools as the legacy Centurion character creation screen.
local surnamePools = {
    HUMAN = {
        "Ashcroft", "Ashford", "Barlow", "Bellamy", "Blackwood", "Brightmore", "Carrow", "Caulfield",
        "Cranwell", "Darrow", "Deveraux", "Dunwich", "Eastvale", "Fairbanks", "Fenwick", "Galloway", "Garrick",
        "Greyson", "Halstead", "Hartwell", "Havelock", "Holloway", "Kingsley", "Lockhart", "Marsden", "Merrick",
        "Norwood", "Oakhurst", "Pemberton", "Quinley", "Radcliffe", "Ravenholt", "Redpath", "Rothwell",
        "Sandover", "Shawcross", "Stanwick", "Stoneleigh", "Thornbury", "Vanbrook", "Wexford", "Whitlock",
        "Winslow", "Wycliffe",
    },
    ORC = {
        "Axebreaker", "Blackfang", "Bladefury", "Bloodaxe", "Bloodfist", "Bloodhowl", "Bonecrusher", "Darkmaul",
        "Deathfury", "Doomaxe", "Dreadfist", "Emberfist", "Feltusk", "Fellblade", "Gorefang", "Grimaxe",
        "Grimjaw", "Grimtusk", "Ironfist", "Ironjaw", "Ironmaul", "Rageblade", "Ragefist", "Redtusk",
        "Ruinhowl", "Savagehide", "Scarfang", "Screamblade", "Skullcleave", "Steelfang", "Stonefury",
        "Stormfang", "Thunderaxe", "Warfang", "Warhowl", "Wolfrider", "Wrathblade",
    },
    DWARF = {
        "Anvilfist", "Anvilmar", "Barrelbelt", "Battlebrow", "Brewmantle", "Cinderforge", "Coalbraid",
        "Coldanvil", "Copperkeg", "Deepdelve", "Deepforge", "Direhammer", "Emberforge", "Flintbrow",
        "Forgewright", "Frostbeard", "Gemcutter", "Goldbraid", "Granitefist", "Grimbolt", "Hammerfall",
        "Hammerhold", "Ironbrow", "Ironkeg", "Ironshale", "Kegsmasher", "Longbeard", "Orebender", "Quarrystone",
        "Sootbeard", "Steelgrip", "Stonefist", "Stonehelm", "Stormbrew", "Thunderbrew", "Wildhammer",
        "Winterforge",
    },
    NIGHTELF = {
        "Ashenbough", "Bladeleaf", "Briarwind", "Dawnstrider", "Dewbright", "Duskwhisper", "Elunesong",
        "Feathermoon", "Fernbloom", "Frostglade", "Gladewalker", "Glaivewind", "Larkwing", "Leafwhisper",
        "Mistwood", "Moonbreeze", "Mooncaller", "Moonfall", "Moonshadow", "Nightbloom", "Nightbreeze",
        "Nightglade", "Nightsong", "Oakenmoon", "Owlsong", "Ravenwing", "Sablewind", "Shadecrest",
        "Silverbough", "Silverleaf", "Starbreeze", "Starcaller", "Starweaver", "Swiftwind", "Thistlebrook",
        "Thornbloom", "Wildbloom", "Willowbark", "Wolfsong",
    },
    SCOURGE = {
        "Ashbone", "Ashenmourn", "Bittergrave", "Blackmire", "Bonecrypt", "Cinderbone", "Coldgrave",
        "Coldheart", "Corpsewood", "Darkmourn", "Deadmarsh", "Deathbough", "Dirgewood", "Dreadmourn",
        "Duskbane", "Gallowsworn", "Gloomvale", "Gravemire", "Graveswood", "Grimward", "Hollowbone",
        "Hollowgrave", "Marrowbane", "Mortlake", "Mournfall", "Nightgrave", "Pallidmoor", "Plaguewood",
        "Quietgrave", "Ravenmourn", "Rotheart", "Rotwood", "Sablecrypt", "Shadegrave", "Shroudveil",
        "Silentgrave", "Sorrowmoor", "Stitchbone", "Tombwood", "Wormwood",
    },
    TAUREN = {
        "Bloodhoof", "Cloudmane", "Dawnhorn", "Deeproot", "Earthhoof", "Elderhoof", "Greatmane", "Grimtotem",
        "Heavyhoof", "Highmountain", "Longhorn", "Mistrunner", "Mossrunner", "Oakenhoof", "Plainstrider",
        "Proudhorn", "Rainchaser", "Ragetotem", "Redhoof", "Riverhorn", "Runetotem", "Sagehorn", "Silverhorn",
        "Skychaser", "Skyhorn", "Skyseer", "Snowhoof", "Spiritmane", "Stargrazer", "Stonehoof", "Stormhoof",
        "Stouthoof", "Sunwalker", "Swiftmane", "Tallgrass", "Thunderhoof", "Thunderhorn", "Whitehorn",
        "Wildhorn", "Wildmane", "Windmane", "Windtotem", "Wisemane",
    },
    GNOME = {
        "Bellowspark", "Boltwhistle", "Brasscog", "Coilspring", "Cogspark", "Copperbolt", "Cranktooth",
        "Dialspin", "Emberfuse", "Fizzlebang", "Fizzlespark", "Fusebox", "Gadgetspring", "Gearloose",
        "Gearspanner", "Gizmospark", "Gyrowrench", "Hexnut", "Ironspanner", "Knobtwist", "Nimblefinger",
        "Nutbolt", "Overcrank", "Pipewrench", "Quickfuse", "Ratchetcog", "Rivetspark", "Sparkfizzle",
        "Sprocketgear", "Steamvalve", "Tinkerpop", "Tinkerspan", "Twistbolt", "Voltcap", "Whirlygig",
        "Zapwhistle",
    },
    TROLL = {
        "Amani", "Bloodscalp", "Bogstalker", "Bonecharm", "Bonerattle", "Darkspear", "Deathmask", "Drakkari",
        "Dreadmask", "Fetishclaw", "Frostmane", "Grimfeather", "Gurubashi", "Hakkari", "Headhunter",
        "Hexcaller", "Hexfang", "Jujuhand", "Lashtail", "Marshwalker", "Mojoheart", "Mossflayer", "Ragefang",
        "Sandfury", "Serpentcoil", "Shadowpine", "Spiritmask", "Swampfang", "Vilebranch", "Voodoofang",
        "Wildmask", "Witherbark",
    },
    BLOODELF = {
        "Bloodwrath", "Crimsonveil", "Dawnblade", "Dawnfire", "Dawnstar", "Duskblade", "Duskwither",
        "Emberfall", "Emberlight", "Eversong", "Felbane", "Firesong", "Goldenbough", "Manaveil", "Morningsong",
        "Phoenixfall", "Runeveil", "Sablewing", "Solarblade", "Sunbinder", "Sunfury", "Sunmender", "Sunsorrow",
        "Sunward", "Thornblade", "Truefire",
    },
    DRAENEI = {
        "Aetherwing", "Beaconlight", "Brightsoul", "Crystalsong", "Crystalvein", "Dawnbinder", "Dawnhammer",
        "Dawnspire", "Dawnward", "Everlight", "Faithbound", "Farseeker", "Glimmerward", "Holyward",
        "Hopebringer", "Keeplight", "Lightbearer", "Lightbinder", "Lightsworn", "Lightward", "Lucidsong",
        "Lumenveil", "Mercyhand", "Naarusworn", "Nobleheart", "Oathlight", "Prismwing", "Purelight",
        "Quietmind", "Radiantforge", "Runewatch", "Sablevault", "Sanctumward", "Shieldlight", "Soulmender",
        "Starforge", "Sunmantle", "Templeward", "Truelight", "Voidbane", "Warpstrider", "Wayfinder",
        "Wisdomlight",
    },
    SKYBORNE = {
        "Arcwhisper", "Aurasong", "Cloudreader", "Dawnscribe", "Eldersky", "Farheart", "Glyphwind", "Highquill",
        "Highstar", "Leylight", "Leysinger", "Loreweaver", "Mistscribe", "Moonquill", "Runesky", "Scrollkeeper",
        "Silverquill", "Skyscholar", "Spellwind", "Spirewatch", "Starquill", "Starscribe", "Stillwind",
        "Sunquill", "Veilreader", "Wardlight", "Windscribe", "Wisewing",
    },
    WINDSHAPER = {
        "Airdancer", "Breezeborn", "Cloudcaller", "Cloudstrider", "Downbreeze", "Drifthaven", "Fairwind",
        "Farwing", "Featherfall", "Galeheart", "Galesinger", "Galewing", "Highfeather", "Mistwing", "Rainsong",
        "Skycaller", "Skydancer", "Skywarden", "Softgale", "Stormglide", "Stormsight", "Swiftgale",
        "Thunderwing", "Whisperwind", "Windcaller", "Windrider", "Windsworn", "Zephyrsong",
    },
}

local function SurnamesEnabled()
    return GetCenturionCharacterLimit() ~= nil
end

local function ReadSurname(editBox)
    local surname = (editBox:GetText() or ""):match("^%s*(.-)%s*$")
    if surname == "" then
        return nil, "Your character needs a last name."
    end
    -- As in the old character screens, the realm validates non-ASCII names.
    local lower = surname:lower()
    if #surname < 2 or #surname > 12 or surname:find("[%s%p%d%c]") or lower:find("(.)%1%1") then
        return nil, "invalid"
    end
    return surname
end

local createFirst = CharacterCreateNameEdit
local createFirstLabel
for _, region in ipairs({createFirst:GetRegions()}) do
    if region.GetText and region:GetText() == NAME then
        createFirstLabel = region
        break
    end
end

local createLast = CreateFrame("EditBox", "CharacterCreateSurnameEdit", CharacterCreateFrame)
createLast:Hide()
createLast:SetSize(156, 40)
createLast:SetPoint("LEFT", createFirst, "RIGHT", 8, 0)
createLast:SetMaxLetters(12)
createLast:SetAutoFocus(false)
createLast:SetFontObject(GlueEditBoxFont)
createLast:SetTextInsets(createFirst:GetTextInsets())
createLast:SetBackdrop(createFirst:GetBackdrop())
createLast:SetBackdropBorderColor(createFirst:GetBackdropBorderColor())
table.insert(FRAMES_TO_BACKDROP_COLOR, createLast:GetName())

local createLastLabel = createLast:CreateFontString(nil, "BACKGROUND", "GlueFontNormalLarge")
createLastLabel:SetSize(256, 64)
createLastLabel:SetPoint("BOTTOM", createLast, "TOP", 0, -23)
createLastLabel:SetText("Last Name")

local randomLast = CreateFrame("Button", "CharacterCreateRandomSurname", createLast, "GlueButtonSmallTemplate")
randomLast:SetText(RANDOMIZE)
randomLast:SetSize(randomLast:GetTextWidth() + 50, 30)
randomLast:SetPoint("TOP", createLast, "BOTTOM", 0, 7)
randomLast:SetScript("OnUpdate", CharacterCreate_DeathKnightSwap)
randomLast:SetScript("OnClick", function()
    local _, race = GetNameForRace()
    local pool = surnamePools[(race or ""):upper()]
    if pool then
        local pick = pool[math.random(#pool)]
        if pick == createLast:GetText() then
            pick = pool[math.random(#pool)]
        end
        createLast:SetText(pick)
    end
    PlaySound("gsCharacterCreationLook")
end)

createLast:SetScript("OnTabPressed", function() createFirst:SetFocus() end)
createLast:SetScript("OnEnterPressed", function() CharacterCreate_Okay() end)
createLast:SetScript("OnEscapePressed", function() CharacterCreate_Back() end)

local stockCreateOnShow = CharacterCreate_OnShow
function CharacterCreate_OnShow(...)
    stockCreateOnShow(...)
    local paired = SurnamesEnabled()
    createFirst:ClearAllPoints()
    createFirst:SetPoint("BOTTOM", CharacterCreateFrame, "BOTTOM", paired and -82 or 0, 55)
    if createFirstLabel then
        createFirstLabel:SetText(paired and "First Name" or NAME)
    end
    createLast:SetText("")
    if paired then
        createFirst:SetScript("OnTabPressed", function() createLast:SetFocus() end)
        if PAID_SERVICE_TYPE then
            local first, last = (PaidChange_GetName() or ""):match("^(%S+)%s+(%S+)")
            if first then
                createFirst:SetText(first)
                createLast:SetText(last)
            end
        end
        createLast:Show()
    else
        createFirst:SetScript("OnTabPressed", nil)
        createLast:Hide()
    end
end

local stockCreateOkay = CharacterCreate_Okay
function CharacterCreate_Okay(...)
    if SurnamesEnabled() then
        local surname, problem = ReadSurname(createLast)
        if problem then
            if problem == "invalid" then
                problem = "That is not a valid last name.\n\nLetters only, between 2 and 12 of them, and no more than two of the same letter in a row."
            end
            GlueDialog_Show("OKAY", problem)
            createLast:SetFocus()
            return
        end
        CenturionGlueRequest("SURNAME\t" .. createFirst:GetText() .. "\t" .. surname)
    end
    return stockCreateOkay(...)
end

local renameFirst = CharacterRenameEditBox
local renameLast = CreateFrame("EditBox", "CharacterRenameSurnameEditBox", CharacterRenameDialog)
renameLast:Hide()
renameLast:SetSize(130, 32)
renameLast:SetPoint("LEFT", renameFirst, "RIGHT", 28, 0)
renameLast:SetMaxLetters(12)
renameLast:SetHistoryLines(1)
renameLast:SetAutoFocus(false)
renameLast:SetFontObject(GlueFontHighlight)

local leftBorder = renameLast:CreateTexture(nil, "ARTWORK")
leftBorder:SetTexture("Interface\\ChatFrame\\UI-ChatInputBorder-Left")
leftBorder:SetSize(75, 32)
leftBorder:SetPoint("LEFT", renameLast, "LEFT", -10, 0)
leftBorder:SetTexCoord(0, 0.29296875, 0, 1)

local rightBorder = renameLast:CreateTexture(nil, "ARTWORK")
rightBorder:SetTexture("Interface\\ChatFrame\\UI-ChatInputBorder-Right")
rightBorder:SetSize(75, 32)
rightBorder:SetPoint("RIGHT", renameLast, "RIGHT", 10, 0)
rightBorder:SetTexCoord(0.70703125, 1, 0, 1)

local renameFirstLabel = renameLast:CreateFontString(nil, "ARTWORK", "GlueFontNormalSmall")
renameFirstLabel:SetPoint("BOTTOM", renameFirst, "TOP", 0, 1)
renameFirstLabel:SetText("First Name")

local renameLastLabel = renameLast:CreateFontString(nil, "ARTWORK", "GlueFontNormalSmall")
renameLastLabel:SetPoint("BOTTOM", renameLast, "TOP", 0, 1)
renameLastLabel:SetText("Last Name")

renameLast:SetScript("OnTabPressed", function() renameFirst:SetFocus() end)
renameLast:SetScript("OnEnterPressed", function() CharacterRenameButton1:Click() end)
renameLast:SetScript("OnEscapePressed", function() CharacterRenameDialog:Hide() end)
CharacterRenameDialog:HookScript("OnHide", function() renameLast:SetText("") end)

local stockSelectOnEvent = CharacterSelect_OnEvent
function CharacterSelect_OnEvent(self, event, ...)
    stockSelectOnEvent(self, event, ...)
    if event ~= "FORCE_RENAME_CHARACTER" then
        return
    end

    local paired = SurnamesEnabled()
    renameFirst:ClearAllPoints()
    renameFirst:SetPoint("TOP", CharacterRenameText2, "BOTTOM", paired and -79 or 0, paired and -20 or -5)
    if paired then
        renameFirst:SetScript("OnTabPressed", function() renameLast:SetFocus() end)
        -- Entering the world again can repeat this event while the prompt is open.
        if renameFirst:GetText() == "" and renameLast:GetText() == "" then
            local current = GetCharacterInfo(CharacterSelect.selectedIndex) or ""
            renameLast:SetText(current:match("^%S+%s+(%S+)") or "")
        end
        renameLast:Show()
    else
        renameFirst:SetScript("OnTabPressed", nil)
        renameLast:Hide()
    end
    CharacterRenameText2:SetText(CHAR_RENAME_INSTRUCTIONS)
    CharacterRenameText2:SetTextColor(1, 0.82, 0)
    if renameFirst:GetText() == "" then
        renameFirst:SetFocus()
    end
end

local stockRename = RenameCharacter
function RenameCharacter(index, name, ...)
    if SurnamesEnabled() and renameLast:IsShown() then
        local surname, problem = ReadSurname(renameLast)
        if problem then
            if problem == "invalid" then
                problem = "That is not a valid last name: letters only, 2 to 12 of them, and no more than two of the same letter in a row."
            end
            CharacterRenameText2:SetText(problem)
            CharacterRenameText2:SetTextColor(1, 0.3, 0.3)
            renameLast:SetFocus()
            return
        end
        CenturionGlueRequest("SURNAME\t" .. (name or "") .. "\t" .. surname)
    end
    return stockRename(index, name, ...)
end
)lua";

}
