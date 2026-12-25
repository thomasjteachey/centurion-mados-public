-- CenturionCombatInput.lua - WoW Forever's cast on key press, press and hold casting and
-- mouseover casting for the action bars.
--
-- What Forever does:
--   * ActionButtonUseKeyDown (default 1): a bound key uses its action button when it goes down;
--     0 uses it when the key comes up, as 3.3.5 does. Mouse clicks always act on release.
--   * ActionButtonUseKeyHeldSpell (default 0, "Press and Hold Casting"): with cast on key press
--     on, holding the key keeps casting the spell; the key coming up ends it.
--   * enableMouseoverCast (default 0) with the MOUSEOVERCAST modified click (default NONE): an
--     action button's spell goes to the unit under the cursor, in the world or a unit frame,
--     when the spell fits it (helpful on a friend, harmful on anything else).
--
-- 3.3.5's own key handlers (ActionButtonDown/Up and the other bars') only push the button on
-- key down and click it on key up; they are replaced here. The repeat of a held
-- spell is done by Forever's client (UseAction with isKeyPress, ReleaseAction): here it is the
-- OnUpdate below.

local GetCVarBool = GetCVarBool;

--------------------------------------------------------------------------------------------
-- Forever API the code below is written against
--------------------------------------------------------------------------------------------
C_ActionBar = C_ActionBar or {};
C_PlayerInteractionManager = C_PlayerInteractionManager or {};
Enum = Enum or {};
Enum.SoftTargetEnableFlags = Enum.SoftTargetEnableFlags or { None = 0, Gamepad = 1, Kbm = 2, Any = 3 };

-- helpful, harmful for an action slot; both nil for a spell that is neither (or not a spell)
local function ActionAlignment(action)
	local kind, id, subType = GetActionInfo(action);
	if ( kind == "spell" and id and id > 0 ) then
		return IsHelpfulSpell(id, subType), IsHarmfulSpell(id, subType);
	elseif ( kind == "item" and id ) then
		return IsHelpfulItem(id), IsHarmfulItem(id);
	elseif ( kind == "macro" and id ) then
		local spell = GetMacroSpell(id);
		if ( spell ) then
			return IsHelpfulSpell(spell), IsHarmfulSpell(spell);
		end
		local item = GetMacroItem(id);
		if ( item ) then
			return IsHelpfulItem(item), IsHarmfulItem(item);
		end
	end
end

function C_ActionBar.IsHelpfulAction(action, useNeutral)
	local helpful, harmful = ActionAlignment(action);
	return (helpful and true) or (useNeutral and not harmful) or false;
end

function C_ActionBar.IsHarmfulAction(action, useNeutral)
	local helpful, harmful = ActionAlignment(action);
	return (harmful and true) or (useNeutral and not helpful) or false;
end

-- softinteract, anyinteract and the stock tokens (Ui/CombatInput.cpp).
function C_PlayerInteractionManager.InteractUnit(unit, exactMatch)
	return InteractUnit(unit, exactMatch) and true or false;
end

function IsMouseoverCastSupported()
	return true;
end

--------------------------------------------------------------------------------------------
-- Mouseover casting
--------------------------------------------------------------------------------------------
local StockGetModifiedUnit = SecureButton_GetModifiedUnit;

-- Mouseover casting is on, and its key (if it has one) is held.
local function MouseoverCastActive()
	if ( not GetCVarBool("enableMouseoverCast") ) then
		return false;
	end
	return GetModifiedClick("MOUSEOVERCAST") == "NONE" or IsModifiedClick("MOUSEOVERCAST");
end

-- Whether the button's action belongs on the unit under the mouse: a friend takes anything but
-- a harmful action, everyone else anything but a helpful one.
local function FitsMouseover(button, mouseButton)
	local slot = ActionButton_CalculateAction(button, mouseButton);
	if ( UnitIsFriend("player", "mouseover") ) then
		return C_ActionBar.IsHelpfulAction(slot, true);
	end
	return C_ActionBar.IsHarmfulAction(slot, true);
end

-- A button with a unit of its own keeps it; mouseover comes before self and focus cast.
function SecureButton_GetModifiedUnit(self, button)
	local takesMouseover = SecureButton_GetModifiedAttribute(self, "checkmouseovercast", button)
		and not SecureButton_GetModifiedAttribute(self, "unit", button);
	if ( takesMouseover and UnitExists("mouseover") and MouseoverCastActive() and FitsMouseover(self, button) ) then
		-- a spell still waiting for a click would take the new target instead
		if ( SpellIsTargeting() ) then
			SpellStopTargeting();
		end
		return "mouseover";
	end
	return StockGetModifiedUnit(self, button);
end

local function MarkMouseoverCast(button)
	if ( button and button.SetAttribute ) then
		button:SetAttribute("checkmouseovercast", true);
	end
end

for index = 1, 12 do
	MarkMouseoverCast(_G["ActionButton" .. index]);
	MarkMouseoverCast(_G["BonusActionButton" .. index]);
	MarkMouseoverCast(_G["MultiBarBottomLeftButton" .. index]);
	MarkMouseoverCast(_G["MultiBarBottomRightButton" .. index]);
	MarkMouseoverCast(_G["MultiBarRightButton" .. index]);
	MarkMouseoverCast(_G["MultiBarLeftButton" .. index]);
	MarkMouseoverCast(_G["VehicleMenuBarActionButton" .. index]);
end

--------------------------------------------------------------------------------------------
-- Press and hold casting
--------------------------------------------------------------------------------------------
-- Blizzard's rule for it: only spells, only from a key (or a pad button); macros, items and
-- mouse clicks never repeat. The repeat here presses the button again whenever the spell
-- could go off: not while casting or channelling, on cooldown, out of range or unusable.
local RETRY, RETRY_MAX = 0.2, 1.6;
local held, heldAction, nextTry, retry, lastTry;

local driver = CreateFrame("Frame");
driver:Hide();

local function StopHold()
	held = nil;
	driver:Hide();
end

-- Whether pressing the held button again right now would cast its spell once more. The second
-- result says it never will (not a spell); the third that the spell is under way or cooling down.
local function CanRepeat(action)
	local kind, id, subType = GetActionInfo(action);
	if ( kind ~= "spell" or not id or id <= 0 ) then
		return false, true;
	end
	if ( IsAttackAction(action) or IsAutoRepeatAction(action) ) then
		-- these repeat by themselves, and a second press would stop them
		return false, true;
	end
	if ( IsCurrentAction(action) or UnitCastingInfo("player") or UnitChannelInfo("player") ) then
		return false, false, true;
	end
	local start, duration, enable = GetActionCooldown(action);
	if ( enable == 0 or (start and start > 0 and duration and duration > 0) ) then
		return false, false, true;
	end
	if ( SpellIsTargeting() ) then
		return false;
	end
	if ( not IsUsableAction(action) or IsActionInRange(action) == 0 ) then
		return false;
	end
	-- a spell that is on already (a form, stealth, an aspect, a buff on yourself): another press
	-- would take it off again
	local name = GetSpellName(id, subType == "pet" and BOOKTYPE_PET or BOOKTYPE_SPELL);
	if ( name and UnitBuff("player", name) ) then
		return false;
	end
	return true;
end

driver:SetScript("OnUpdate", function()
	if ( not held ) then
		driver:Hide();
		return;
	end
	if ( not held:IsVisible() or held.action ~= heldAction or not GetCVarBool("ActionButtonUseKeyHeldSpell") ) then
		StopHold();
		return;
	end
	local now = GetTime();
	if ( now < nextTry ) then
		return;
	end
	local ok, never, busy = CanRepeat(heldAction);
	if ( never ) then
		StopHold();
		return;
	end
	if ( not ok ) then
		if ( busy ) then
			-- the last press took: keep the pace
			retry, lastTry = RETRY, nil;
		end
		return;
	end
	if ( lastTry ) then
		-- the last press did nothing (no target, facing away, moving): slow down
		retry = math.min(retry * 2, RETRY_MAX);
	end
	lastTry = now;
	nextTry = now + retry;
	SecureActionButton_OnClick(held, "LeftButton", true);
	ActionButton_UpdateState(held);
end);

-- UseAction(action, unit, button, isKeyPress) in Forever: a key press with the option on.
local function StartHold(button)
	if ( not GetCVarBool("ActionButtonUseKeyHeldSpell") or not button.action ) then
		return;
	end
	held, heldAction = button, button.action;
	retry, lastTry = RETRY, nil;
	nextTry = GetTime() + RETRY;
	driver:Show();
end

-- ReleaseAction(action, unit, button) in Forever.
local function ReleaseHold(button)
	if ( held == button ) then
		StopHold();
	end
end

--------------------------------------------------------------------------------------------
-- Cast on key press
--------------------------------------------------------------------------------------------
-- Which half of a key press uses the button: a button attribute decides for itself
-- (pressAndHoldAction: always the press; useOnKeyDown: true or false), else the cvar.
local function UsesPress(button)
	if ( SecureButton_GetAttribute(button, "pressAndHoldAction") ) then
		return true;
	end
	local own = SecureButton_GetAttribute(button, "useOnKeyDown");
	if ( own ~= nil ) then
		return own and true or false;
	end
	return GetCVarBool("ActionButtonUseKeyDown") and true or false;
end

-- A bound key went down (pressed) or came up on an action button.
function TryUseActionButton(button, pressed)
	pressed = pressed and true or false;
	if ( pressed == UsesPress(button) ) then
		SecureActionButton_OnClick(button, "LeftButton", pressed);
		if ( pressed ) then
			StartHold(button);
		end
	end
	if ( not pressed ) then
		ReleaseHold(button);
	end
	ActionButton_UpdateState(button);
end

-- The look of a key press; both answer whether the button changed.
local function Push(button)
	local changed = button:GetButtonState() == "NORMAL";
	if ( changed ) then
		button:SetButtonState("PUSHED");
	end
	return changed;
end

local function Unpush(button)
	local changed = button:GetButtonState() == "PUSHED";
	if ( changed ) then
		button:SetButtonState("NORMAL");
	end
	return changed;
end

local function KeyPressed(button)
	if ( button ) then
		Push(button);
		TryUseActionButton(button, true);
	end
end

-- evenIfNotPushed: the main bar can change under a held key (a stance, a vehicle), and the
-- button that is there when the key comes up was never pushed.
local function KeyReleased(button, evenIfNotPushed)
	if ( button and (Unpush(button) or evenIfNotPushed) ) then
		TryUseActionButton(button, false);
	end
end

local function MainBarButton(id)
	local bar = "ActionButton";
	if ( VehicleMenuBar:IsShown() and id <= VEHICLE_MAX_ACTIONBUTTONS ) then
		bar = "VehicleMenuBarActionButton";
	elseif ( BonusActionBarFrame:IsShown() ) then
		bar = "BonusActionButton";
	end
	return _G[bar .. id];
end

-- The commands the stock key bindings call.
function ActionButtonDown(id) KeyPressed(MainBarButton(id)); end
function ActionButtonUp(id) KeyReleased(MainBarButton(id), true); end
function MultiActionButtonDown(bar, id) KeyPressed(_G[bar .. "Button" .. id]); end
function MultiActionButtonUp(bar, id) KeyReleased(_G[bar .. "Button" .. id]); end
function MultiCastActionButtonDown(id) KeyPressed(_G["MultiCastActionButton" .. id]); end
function MultiCastActionButtonUp(id)
	KeyReleased(_G["MultiCastActionButton" .. id]);
	MultiCastFlyoutFrame_Hide(MultiCastFlyoutFrame, true);
end

-- The pet bar, and 3.3.5's BonusActionButtonDown/Up, which call these two.
function PetActionButtonDown(id)
	Push(_G["PetActionButton" .. id]);
	if ( GetCVarBool("ActionButtonUseKeyDown") ) then
		CastPetAction(id);
	end
end

function PetActionButtonUp(id)
	if ( Unpush(_G["PetActionButton" .. id]) and not GetCVarBool("ActionButtonUseKeyDown") ) then
		CastPetAction(id);
	end
end

-- Leaving the world or the keyboard going to a text box never sends the key up.
local watcher = CreateFrame("Frame");
watcher:RegisterEvent("PLAYER_ENTERING_WORLD");
watcher:RegisterEvent("PLAYER_DEAD");
watcher:SetScript("OnEvent", StopHold);

-- For the tests.
function CenturionCombatInput_HeldButton()
	return held;
end
