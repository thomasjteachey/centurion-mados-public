// The fight itself: carries out what the server's code decides (PvpCore::BuildClassSpellContext), as the server would.

namespace {

using PlayerbotFight::Event;
using playerbot::PvpClassSpellContext;
using Directive = PvpClassSpellContext::MovementDirective;
using TargetMode = PvpClassSpellContext::TargetMode;

constexpr uint32 SLICE = 50;
constexpr uint32 THINK = 250;
constexpr uint32 COMBAT = 5500;
constexpr float RAGE = 10.0f;               // kept in tenths
constexpr float RUNS = 7.0f;                // yards a second

// A jump to turn round in, as in the server's PlayerbotJumpTurn.cpp: milliseconds.
constexpr uint32 JUMP_LASTS = 825;
constexpr uint32 JUMP_TURNS = 90;           // it leaves the ground first
constexpr uint32 JUMP_HOLDS = 130;          // after the cast it still looks there
constexpr uint32 JUMP_GIVES_UP = 450;
constexpr uint32 ROOM_WAIT = 1000;          // for a stretch to jump along, then it stops instead
constexpr uint32 ROOM_MEMORY = 3000;

// The server's hunters (DriveHunterKiteLoop in PlayerbotPvpLifecycleActions.cpp).
constexpr uint32 DRIVE = 100;
constexpr float PLANT_LEAD = 0.55f;         // seconds before the next Auto Shot it stops for it
constexpr uint32 PLANT_MOST = 2200;
constexpr uint32 MONGOOSE_BITE = 81285;

struct Turn {                               // in the air to cast at somebody it runs from
    uint32 spell = 0;
    ObjectGuid target;
    uint32 began = 0;
    uint32 cast = 0;                        // when it has
};

struct Pending {                            // a spell it has to stop or turn round for
    uint32 spell = 0;
    ObjectGuid target;
    uint32 until = 0;
};

struct Fighter {
    Turn turn;
    Pending pending;
    int32 aim = -1;                         // whom it turns to
    uint32 aimUntil = 0;
    float room = 0.0f;                      // how far its way goes straight on
    uint32 waitsForRoom = 0;                // until when, and until when it has done so lately
    uint32 waitedForRoom = 0;
    uint32 drive = 0;                       // a hunter: when it next looks where to stand
    uint32 driven = 0;                      // until when nothing else says where to
    uint32 planted = 0;                     // until when it stands still for its shot
    uint32 fled = 0;                        // since when it has been running away
    uint32 cornered = 0;                    // until when there is nowhere to run
    std::unique_ptr<Totem> totems[MAX_SUMMON_SLOT];
    uint32 totemUntil[MAX_SUMMON_SLOT] = {};
    uint32 totemNext[MAX_SUMMON_SLOT] = {};
    uint32 totemSpell[MAX_SUMMON_SLOT] = {};
    std::string thought;
    PlayerbotFight::Order order = {PlayerbotFight::WISH_NONE, -1, 0.0f};
    uint32 orderUntil = 0;
    uint32 think = 0;
    uint32 lastCost = 0;                    // when it has paid with mana last
    float swing[2] = {};                    // seconds until the next one
    float shot = 0.0f;
    float carry = 0.0f;                     // power that does not make a whole point yet
    int32 baseHealth = 1;
    int32 baseMana = 0;
    int32 armor = 0;
    float attackPower = 0.0f;
    float spellPower = 0.0f;
    float healPower = 0.0f;
    float weapon[3] = {};                   // what a blow does without attack power
    float pace[3] = {2.0f, 2.0f, 2.8f};
    int32 tree = 0;
    bool busy = false;
    bool prepared = false;
    PlayerbotFight::Shot shotKind = PlayerbotFight::SHOT_NONE;
};

struct Missile {
    uint32 spell;
    int32 from;
    int32 to;
    uint32 lands;
    int32 combo;
    bool shot;
};

bool s_endless;                             // nobody dies or runs out of mana

struct Ground {                             // a spell that lies on a place: blizzard, a trap, consecration
    uint32 spell;
    int32 from;
    float at[3];
    uint32 until;
    uint32 next;
    bool trap;
};

Fighter s_fighters[PlayerbotFight::MOST];
std::vector<Event> s_events;
std::vector<Missile> s_missiles;
std::vector<Ground> s_grounds;
std::unordered_map<uint32, uint32> s_wrapped;

Player* At(int32 slot) { return slot >= 0 && slot < PlayerbotFight::MOST ? s_players[slot].get() : nullptr; }
Fighter& Of(Unit const* unit) { return s_fighters[std::max(0, SlotOf(unit))]; }

void Tell(PlayerbotFight::Kind kind, Unit const* who, Unit const* other = nullptr, uint32 spell = 0, float amount = 0.0f, float seconds = 0.0f) {
    if (SlotOf(who) >= 0) {
        s_events.push_back({kind, SlotOf(who), SlotOf(other), int32(spell), amount, seconds, {0.0f, 0.0f, 0.0f}});
    }
}

void Hit(Player* caster, SpellInfo const* spell, Unit* target, int32 combo, bool triggered, float const* at = nullptr);
void Hurt(Unit* attacker, Unit* victim, SpellInfo const* spell, float amount, uint32 school, bool direct);
void Trigger(Player* caster, uint32 id, Unit* target);

// --- auras ---

void EndAura(Aura* aura) {
    if (!aura->ended) {
        aura->ended = true;
        Tell(PlayerbotFight::KIND_AURA_END, aura->owner, UnitOf(aura->caster), aura->GetId());
    }
}

template <class Which> void EndAuras(Unit* unit, Which which) {
    bool some = false;

    for (auto const& aura : unit->auras) {
        if (!aura->ended && which(aura.get())) {
            EndAura(aura.get());
            some = true;
        }
    }

    if (some) {
        unit->Index();
    }
}

void EndByFlag(Unit* unit, uint32 flags, uint32 but = 0) {
    EndAuras(unit, [&](Aura* aura) { return (aura->info->AuraInterruptFlags & flags) && aura->GetId() != but; });
}

void Refresh(Unit* unit) {
    unit->Index();
    Fighter& self = Of(unit);
    int32 most = self.baseHealth + unit->SumOf(SPELL_AURA_MOD_INCREASE_HEALTH);

    for (AuraEffect const* effect : unit->GetAuraEffectsByType(SPELL_AURA_MOD_STAT)) {
        if (effect->GetMiscValue() == STAT_STAMINA || effect->GetMiscValue() == -1) {
            most += effect->amount * 10;
        }
    }

    most = std::max(1, most);
    unit->health = unit->IsAlive() ? std::clamp(unit->health + std::max(0, most - unit->healthMost), 1, most) : 0;
    unit->healthMost = most;
}

bool IsControl(SpellInfo const* spell) {
    for (AuraType type : {SPELL_AURA_MOD_STUN, SPELL_AURA_MOD_FEAR, SPELL_AURA_MOD_CONFUSE, SPELL_AURA_MOD_ROOT, SPELL_AURA_MOD_SILENCE, SPELL_AURA_TRANSFORM}) {
        if (spell->HasAura(type)) {
            return true;
        }
    }

    return false;
}

// What there can only be one of: on a unit whoever it is from, or of one caster.
bool TakesPlace(SpellInfo const* now, SpellInfo const* old, bool sameCaster) {
    if (now->GetFirstRankSpell() == old->GetFirstRankSpell()) {
        return sameCaster || !(now->HasAura(SPELL_AURA_PERIODIC_DAMAGE) || now->HasAura(SPELL_AURA_PERIODIC_HEAL) || now->HasAura(SPELL_AURA_PERIODIC_LEECH));
    }

    if (now->HasAura(SPELL_AURA_MOD_SHAPESHIFT) && old->HasAura(SPELL_AURA_MOD_SHAPESHIFT)) {
        return sameCaster;
    }

    const SpellSpecificType kind = now->GetSpellSpecific();

    if (kind == SPELL_SPECIFIC_NORMAL || kind != old->GetSpellSpecific()) {
        return false;
    }

    switch (kind) {
        case SPELL_SPECIFIC_CURSE:
        case SPELL_SPECIFIC_STING:
        case SPELL_SPECIFIC_AURA:
        case SPELL_SPECIFIC_SEAL:
        case SPELL_SPECIFIC_HAND:
            return sameCaster;
        case SPELL_SPECIFIC_ASPECT:
        case SPELL_SPECIFIC_MAGE_ARMOR:
        case SPELL_SPECIFIC_WARLOCK_ARMOR:
        case SPELL_SPECIFIC_ELEMENTAL_SHIELD:
            return true;
        default:
            return false;
    }
}

void StopCast(Unit* unit, uint32 type, bool finished) {
    Spell& spell = unit->spells[type];

    if (spell.state == SPELL_STATE_FINISHED) {
        return;
    }

    spell.state = SPELL_STATE_FINISHED;

    if (type == CURRENT_AUTOREPEAT_SPELL || type == CURRENT_MELEE_SPELL) {
        return;
    }

    Tell(PlayerbotFight::KIND_STOP, unit, nullptr, spell.m_spellInfo->Id, finished ? 1.0f : 0.0f);

    if (type == CURRENT_CHANNELED_SPELL && !finished) {
        for (auto const& player : s_players) {
            if (player) {
                EndAuras(player.get(), [&](Aura* aura) { return aura->caster == unit->GetGUID() && aura->info == spell.m_spellInfo; });
            }
        }

        s_grounds.erase(std::remove_if(s_grounds.begin(), s_grounds.end(), [&](Ground const& g) { return g.from == SlotOf(unit) && g.spell == spell.m_spellInfo->Id; }), s_grounds.end());
    }
}

void StopCasts(Unit* unit) {
    StopCast(unit, CURRENT_GENERIC_SPELL, false);
    StopCast(unit, CURRENT_CHANNELED_SPELL, false);
}

void Engage(Unit* one, Unit* other) {
    if (!one || !other || one == other || one->team == other->team) {
        return;
    }

    for (auto pair : {std::make_pair(one, other), std::make_pair(other, one)}) {
        pair.first->combatUntil = s_now + COMBAT;
        auto& ref = pair.first->combat.refs[pair.second->GetGUID().GetRawValue()];

        if (!ref) {
            ref = new PvPCombatReference{pair.second};
        }
    }
}

float HealFactor(Unit const* caster, SpellInfo const* spell, float per, bool heals) {
    return caster && caster->ToPlayer() ? per * (heals ? Of(caster).healPower : spell->SpellFamilyName == SPELLFAMILY_HUNTER || spell->SpellFamilyName == SPELLFAMILY_ROGUE || spell->SpellFamilyName == SPELLFAMILY_WARRIOR ? 0.0f : Of(caster).spellPower) : 0.0f;
}

bool AddAura(Player* caster, SpellInfo const* spell, uint32 mask, Unit* target, int32 combo, bool triggered) {
    if (!target || !target->IsAlive() || !mask) {
        return false;
    }

    int32 duration = spell->Duration;

    if (duration > 0 && spell->DurationMost > duration && combo) {
        duration += (spell->DurationMost - duration) * combo / 5;
    }

    if (target->team != caster->team) {
        if (target->IsImmunedToSpell(spell, caster)) {
            return false;
        }

        for (AuraEffect const* effect : target->GetAuraEffectsByType(SPELL_AURA_MECHANIC_IMMUNITY)) {
            if (spell->GetAllEffectsMechanicMask() & 1u << effect->GetMiscValue()) {
                return false;
            }
        }

        if (IsControl(spell)) {
            const DiminishingGroup group = spell->GetDiminishingReturnsGroupForSpell(triggered);
            duration = duration < 0 ? 10000 : std::min(duration, 10000);

            if (group != DIMINISHING_NONE) {
                auto& known = target->diminishing[group];
                const uint32 often = known.second > s_now ? known.first : 0;

                if (often >= 3) {
                    return false;
                }

                duration >>= often;
                known = {often + 1, s_now + 15000 + duration};
            }
        }
    }

    Aura* same = nullptr;

    for (auto const& old : target->auras) {
        if (old->ended) {
            continue;
        }

        const bool mine = old->caster == caster->GetGUID();

        if (old->info == spell && mine && spell->StackAmount > 1) {
            same = old.get();
        } else if (old->info == spell && TakesPlace(spell, spell, mine)) {
            // The same once more only lasts longer: nobody is told that it ends.
            old->ended = true;
        } else if (TakesPlace(spell, old->info, mine)) {
            EndAura(old.get());
        } else if (mine && old->info != spell && spell->GetSpellSpecific() == SPELL_SPECIFIC_NORMAL && spell->HasAura(SPELL_AURA_MOD_STEALTH) && old->info->HasAura(SPELL_AURA_MOD_STEALTH)) {
            EndAura(old.get());
        }
    }

    // One sheep at a time.
    if (spell->GetSpellSpecific() == SPELL_SPECIFIC_MAGE_POLYMORPH) {
        for (auto const& player : s_players) {
            if (player && player.get() != target) {
                EndAuras(player.get(), [&](Aura* aura) { return aura->caster == caster->GetGUID() && aura->info->GetSpellSpecific() == SPELL_SPECIFIC_MAGE_POLYMORPH; });
            }
        }
    }

    Aura* aura = same;

    if (!aura) {
        target->auras.emplace_back(new Aura);
        aura = target->auras.back().get();
        aura->info = spell;
        aura->caster = caster->GetGUID();
        aura->owner = target;
        aura->charges = int32(spell->ProcCharges);

        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; i++) {
            aura->effects[i].m_base = aura;
            aura->effects[i].index = i;
        }
    } else {
        aura->stacks = uint8(std::min<uint32>(spell->StackAmount, aura->stacks + 1u));
    }

    aura->duration = aura->durationMost = duration == 0 ? -1 : duration;

    for (uint8 i = 0; i < MAX_SPELL_EFFECTS; i++) {
        SpellEffectInfo const& effect = spell->_effects[i];

        if (!effect.IsAura() || !(mask & 1 << i)) {
            continue;
        }

        float amount = float(effect.CalcValue(caster)) + effect.PointsPerComboPoint * combo;
        const float period = effect.Amplitude * 0.001f;

        if (period > 0.0f && duration > 0) {
            const float share = std::min(1.0f, duration / 15000.0f) * period / (duration * 0.001f);

            if (effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE || effect.ApplyAuraName == SPELL_AURA_PERIODIC_LEECH) {
                amount += HealFactor(caster, spell, share, false);
                amount = caster->Modified(spell, SPELLMOD_DOT, amount);

                if (spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE) {
                    amount += Of(caster).attackPower * 0.02f * std::max(1, combo);
                }
            } else if (effect.ApplyAuraName == SPELL_AURA_PERIODIC_HEAL) {
                amount += HealFactor(caster, spell, share, true);
            }
        } else if (effect.ApplyAuraName == SPELL_AURA_SCHOOL_ABSORB) {
            amount += HealFactor(caster, spell, 0.1f, true);
        }

        aura->effects[i].amount = int32(amount) * aura->stacks;
        aura->effects[i].toTick = period;
    }

    // To vanish is to go into stealth.
    if (spell->HasAura(SPELL_AURA_MOD_STEALTH) && !spell->HasAura(SPELL_AURA_MOD_SHAPESHIFT) && caster->GetClass() == CLASS_ROGUE) {
        SpellInfo const* stealth = sSpellMgr->GetSpellInfo(playerbot::Forever::KnownRank(caster, 1784));

        if (stealth && stealth->HasAura(SPELL_AURA_MOD_SHAPESHIFT)) {
            Refresh(target);
            return AddAura(caster, stealth, 7, target, 0, true);
        }
    }

    if (spell->HasAura(SPELL_AURA_FEIGN_DEATH)) {
        aura->duration = aura->durationMost = 1000;
        target->combatUntil = 0;
        target->target.Clear();
        target->victim.Clear();
        playerbot::PvpClassActions::RegisterCasterSpellCooldown(caster, spell->Id, std::chrono::seconds(2));

        for (auto const& player : s_players) {
            if (player && player->team != target->team && player->victim == target->GetGUID()) {
                player->victim.Clear();
            }
        }
    }

    // Whom it takes the reins from does nothing any more.
    if (spell->HasAura(SPELL_AURA_MOD_STUN) || spell->HasAura(SPELL_AURA_MOD_FEAR) || spell->HasAura(SPELL_AURA_MOD_CONFUSE)) {
        StopCasts(target);
    }

    if (spell->HasAura(SPELL_AURA_MOD_SILENCE)) {
        for (uint32 type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL}) {
            if (target->GetCurrentSpell(type) && target->spells[type].m_spellInfo->PreventionType == SPELL_PREVENTION_TYPE_SILENCE) {
                StopCast(target, type, false);
            }
        }
    }

    // What sets free sets free at once.
    for (SpellEffectInfo const& effect : spell->_effects) {
        if (effect.IsAura(SPELL_AURA_MECHANIC_IMMUNITY)) {
            EndAuras(target, [&](Aura* a) { return a != aura && !a->info->IsPositive() && (a->info->GetAllEffectsMechanicMask() & 1u << effect.MiscValue); });
        } else if (effect.IsAura(SPELL_AURA_SCHOOL_IMMUNITY)) {
            EndAuras(target, [&](Aura* a) { return a != aura && !a->info->IsPositive() && (a->info->SchoolMask & effect.MiscValue) && !a->info->HasAttribute(SPELL_ATTR0_UNAFFECTED_BY_INVULNERABILITY); });
        } else if (effect.IsAura(SPELL_AURA_MOD_SHAPESHIFT) && effect.MiscValue != FORM_STEALTH && caster->GetClass() == CLASS_DRUID) {
            EndAuras(target, [&](Aura* a) { return a != aura && !a->info->IsPositive() && (a->info->HasAura(SPELL_AURA_MOD_ROOT) || a->info->HasAura(SPELL_AURA_MOD_DECREASE_SPEED)); });

            if (effect.MiscValue == FORM_CAT) {
                target->power[POWER_ENERGY] = std::max(target->power[POWER_ENERGY], 40);
            } else if (effect.MiscValue == FORM_BEAR || effect.MiscValue == FORM_DIREBEAR) {
                target->power[POWER_RAGE] = 100;
            }
        } else if (effect.IsAura(SPELL_AURA_MOD_STEALTH)) {
            target->combatUntil = 0;
            target->victim.Clear();

            for (auto const& player : s_players) {
                if (player && player->team != target->team) {
                    player->victim = player->victim == target->GetGUID() ? ObjectGuid::Empty : player->victim;
                    player->target = player->target == target->GetGUID() ? ObjectGuid::Empty : player->target;
                }
            }
        }
    }

    Refresh(target);
    Tell(PlayerbotFight::KIND_AURA, target, caster, spell->Id, float(aura->stacks), aura->duration * 0.001f);
    return true;
}

// --- harm and healing ---

void Reward(Unit* unit, float dealt) {
    if (unit->GetPowerType() == POWER_RAGE) {
        unit->power[POWER_RAGE] = std::min(1000, unit->power[POWER_RAGE] + int32(dealt * RAGE));
    }
}

void StopTurn(Unit* unit) {
    if (SlotOf(unit) < 0) {
        return;
    }

    Of(unit).turn = Turn();
    Of(unit).pending = Pending();

    if (Player* player = unit->ToPlayer()) {
        player->jumps = false;
    }
}

void Fall(Unit* victim, Unit* killer) {
    victim->health = 0;
    StopTurn(victim);
    StopCasts(victim);
    StopCast(victim, CURRENT_AUTOREPEAT_SPELL, false);
    StopCast(victim, CURRENT_MELEE_SPELL, false);
    EndAuras(victim, [](Aura*) { return true; });

    for (int32 i = 0; i < MAX_SUMMON_SLOT; i++) {
        Of(victim).totems[i].reset();
        victim->m_SummonSlot[i].Clear();
    }

    for (auto const& player : s_players) {
        if (!player) {
            continue;
        }

        player->victim = player->victim == victim->GetGUID() ? ObjectGuid::Empty : player->victim;
        player->target = player->target == victim->GetGUID() ? ObjectGuid::Empty : player->target;
        auto ref = player->combat.refs.find(victim->GetGUID().GetRawValue());

        if (ref != player->combat.refs.end()) {
            delete ref->second;
            player->combat.refs.erase(ref);
        }
    }

    Tell(PlayerbotFight::KIND_FALL, victim, killer);
}

float Taken(Unit const* attacker, Unit const* victim, uint32 school) {
    float share = victim->ShareOf(SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN, school) * attacker->ShareOf(SPELL_AURA_MOD_DAMAGE_PERCENT_DONE, school);

    if (school & SPELL_SCHOOL_MASK_NORMAL) {
        float armor = float(Of(victim).armor);

        for (AuraEffect const* effect : victim->GetAuraEffectsByType(SPELL_AURA_MOD_RESISTANCE)) {
            armor += effect->GetMiscValue() & 1 ? effect->amount : 0;
        }

        if (victim->shapeForm == FORM_BEAR || victim->shapeForm == FORM_DIREBEAR) {
            armor *= 4.0f;
        }

        armor = std::max(0.0f, armor);
        share *= 1.0f - std::min(0.75f, armor / (armor + 5500.0f));
    } else {
        share *= frand(0.85f, 1.0f);
    }

    return share;
}

void Hurt(Unit* attacker, Unit* victim, SpellInfo const* spell, float amount, uint32 school, bool direct) {
    if (!attacker || !victim || !victim->IsAlive() || amount <= 0.0f) {
        return;
    }

    Engage(attacker, victim);

    for (AuraType type : {SPELL_AURA_SCHOOL_IMMUNITY, SPELL_AURA_DAMAGE_IMMUNITY}) {
        for (AuraEffect const* effect : victim->GetAuraEffectsByType(type)) {
            if (uint32(effect->GetMiscValue()) & school) {
                return;
            }
        }
    }

    amount *= Taken(attacker, victim, school);
    bool emptied = false;

    for (AuraEffect* effect : victim->GetAuraEffectsByType(SPELL_AURA_SCHOOL_ABSORB)) {
        if ((uint32(effect->GetMiscValue()) & school) && effect->amount > 0) {
            const int32 part = std::min(effect->amount, int32(amount));
            effect->amount -= part;
            amount -= part;

            if (effect->amount <= 0) {
                EndAura(effect->m_base);
                emptied = true;
            }
        }
    }

    for (AuraEffect* effect : victim->GetAuraEffectsByType(SPELL_AURA_MANA_SHIELD)) {
        const int32 part = std::min({effect->amount, int32(amount), victim->power[POWER_MANA] / 2});
        effect->amount -= part;
        amount -= part;
        victim->power[POWER_MANA] -= part * 2;

        if (effect->amount <= 0 || victim->power[POWER_MANA] < 2) {
            EndAura(effect->m_base);
            emptied = true;
        }
    }

    if (emptied) {
        Refresh(victim);
    }

    const int32 loss = int32(amount);
    const uint32 but = direct || !spell ? 0 : spell->Id;
    EndAuras(victim, [&](Aura* aura) {
        if (aura->info->IsPositive() && !(aura->info->AuraInterruptFlags & AURA_INTERRUPT_FLAG_TAKE_DAMAGE)) {
            return false;
        }

        if ((aura->info->AuraInterruptFlags & AURA_INTERRUPT_FLAG_TAKE_DAMAGE) || (direct && (aura->info->AuraInterruptFlags & AURA_INTERRUPT_FLAG_DIRECT_DAMAGE))) {
            return aura->GetId() != but || !spell;
        }

        // Fear breaks when somebody else strikes, roots after enough of it.
        if (aura->info->HasAura(SPELL_AURA_MOD_FEAR) || aura->info->HasAura(SPELL_AURA_MOD_ROOT)) {
            aura->hurt += aura->GetId() == but ? 0 : loss;
            return aura->hurt > 700 || (aura->info->HasAura(SPELL_AURA_MOD_FEAR) && aura->caster != attacker->GetGUID() && direct);
        }

        return false;
    });

    // A blow sets a cast back, and a channel forward.
    if (direct && loss > 0) {
        if (Spell* cast = victim->GetCurrentSpell(CURRENT_GENERIC_SPELL); cast && cast->castTime > 0 && !victim->HasAuraType(SPELL_AURA_REDUCE_PUSHBACK) && roll_chance_i(35)) {
            cast->left = std::min(cast->castTime, cast->left + 500);
        }

        if (victim->GetPowerType() == POWER_RAGE) {
            Reward(victim, loss * 2.5f / 230.0f);
        }
    }

    Tell(PlayerbotFight::KIND_HURT, victim, attacker, spell ? spell->Id : 0, float(loss));
    victim->health -= loss;

    if (victim->health <= 0 && s_endless) {
        victim->health = victim->healthMost;
    } else if (victim->health <= 0) {
        Fall(victim, attacker);
    }
}

void Heal(Unit* healer, Unit* target, SpellInfo const* spell, float amount) {
    if (!target || !target->IsAlive() || amount <= 0.0f) {
        return;
    }

    amount *= target->ShareOf(SPELL_AURA_MOD_HEALING_PCT) * (healer ? healer->ShareOf(SPELL_AURA_MOD_HEALING_DONE_PERCENT) : 1.0f);
    const int32 gain = std::min(int32(amount), target->healthMost - target->health);
    target->health += std::max(0, gain);

    if (healer && target->IsInCombat()) {
        healer->combatUntil = std::max(healer->combatUntil, s_now + COMBAT);
    }

    Tell(PlayerbotFight::KIND_HEAL, target, healer, spell ? spell->Id : 0, float(std::max(0, gain)));
}

float Blow(Unit const* unit, int32 hand) {
    Fighter const& self = Of(unit);
    float power = self.attackPower + unit->SumOf(hand == 2 ? SPELL_AURA_MOD_RANGED_ATTACK_POWER : SPELL_AURA_MOD_ATTACK_POWER);
    float base = self.weapon[hand];
    float pace = self.pace[hand];

    if (unit->shapeForm == FORM_CAT) {
        base = 55.0f;
        pace = 1.0f;
    } else if (unit->shapeForm == FORM_BEAR || unit->shapeForm == FORM_DIREBEAR) {
        base = 140.0f;
        pace = 2.5f;
    }

    return std::max(1.0f, (base + std::max(0.0f, power) / 14.0f * pace) * frand(0.85f, 1.15f) * (hand == 1 ? 0.6f : 1.0f));
}

float PaceOf(Unit const* unit, int32 hand) {
    const float pace = hand != 2 && unit->shapeForm == FORM_CAT ? 1.0f : hand != 2 && (unit->shapeForm == FORM_BEAR || unit->shapeForm == FORM_DIREBEAR) ? 2.5f : Of(unit).pace[hand];
    const float haste = hand == 2 ? unit->ShareOf(SPELL_AURA_MOD_RANGED_HASTE) : unit->ShareOf(SPELL_AURA_MOD_MELEE_HASTE) * unit->ShareOf(SPELL_AURA_MOD_ATTACKSPEED) * unit->ShareOf(SPELL_AURA_MELEE_SLOW);
    return pace / std::max(0.2f, haste);
}

// Whether a blow is dodged or parried, and what that opens for whom.
bool Avoids(Unit* attacker, Unit* victim, bool ranged, bool certain) {
    if (certain || victim->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING)) {
        return false;
    }

    const bool front = victim->HasInArc(float(M_PI), attacker);
    const float dodge = ranged ? 0.0f : 5.0f + victim->SumOf(SPELL_AURA_MOD_DODGE_PERCENT) + (victim->GetClass() == CLASS_ROGUE ? 8.0f : 0.0f);
    const bool arms = victim->GetClass() != CLASS_DRUID && victim->GetClass() != CLASS_PRIEST && victim->GetClass() != CLASS_MAGE && victim->GetClass() != CLASS_WARLOCK;
    const float parry = ranged || !front || !arms ? 0.0f : 5.0f + victim->SumOf(SPELL_AURA_MOD_PARRY_PERCENT);
    const float roll = Dice() * 100.0f;

    if (roll >= dodge + parry + 4.0f) {
        return false;
    }

    if (roll < dodge) {
        victim->aftermath[AURA_STATE_DEFENSE] = s_now + 5000;

        if (attacker->GetClass() == CLASS_WARRIOR) {        // Overpower
            attacker->comboTarget = victim->GetGUID();
            attacker->combo = std::max(1, attacker->combo);
        }
    } else if (roll < dodge + parry) {
        victim->aftermath[AURA_STATE_DEFENSE] = s_now + 5000;
        victim->aftermath[AURA_STATE_HUNTER_PARRY] = s_now + 5000;
    }

    return true;
}

void Procs(Player* attacker, Unit* victim, bool ranged) {
    // Copies: a proc may put an end to the aura that it comes from.
    const Unit::AuraEffectList mine = attacker->GetAuraEffectsByType(SPELL_AURA_PROC_TRIGGER_SPELL);
    std::vector<std::pair<uint32, Aura*>> done;

    for (AuraEffect* effect : mine) {
        SpellInfo const* spell = effect->GetSpellInfo();

        if (!(spell->ProcFlags & (ranged ? 0x140 : 0x14))) {
            continue;
        }

        const bool seal = spell->GetSpellSpecific() == SPELL_SPECIFIC_SEAL;
        const float chance = seal ? 7.0f * Of(attacker).pace[0] / 60.0f * 100.0f : float(spell->ProcChance);

        if (roll_chance_f(chance)) {
            done.emplace_back(effect->GetSpellEffectInfo().TriggerSpell, effect->m_base);
        }
    }

    for (auto const& proc : done) {
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(proc.first);

        if (spell && victim->IsAlive()) {
            Trigger(attacker, proc.first, spell->IsPositive() ? static_cast<Unit*>(attacker) : victim);
        }
    }

    Player* struck = victim->ToPlayer();

    if (!struck || !struck->IsAlive() || !attacker->IsAlive()) {
        return;
    }

    const Unit::AuraEffectList its = struck->GetAuraEffectsByType(SPELL_AURA_PROC_TRIGGER_SPELL);
    done.clear();

    for (AuraEffect* effect : its) {
        SpellInfo const* spell = effect->GetSpellInfo();
        const bool shield = spell->GetSpellSpecific() == SPELL_SPECIFIC_ELEMENTAL_SHIELD;

        if ((spell->ProcFlags & (ranged ? 0x280 : 0x28)) && roll_chance_f(shield ? 60.0f : std::min(50.0f, float(spell->ProcChance)))) {
            done.emplace_back(effect->GetSpellEffectInfo().TriggerSpell, effect->m_base);
        }
    }

    bool spent = false;

    for (auto const& proc : done) {
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(proc.first);

        if (proc.second->charges > 0 && --proc.second->charges == 0) {
            EndAura(proc.second);
            spent = true;
        }

        if (!spell || !attacker->IsAlive() || !struck->IsAlive()) {
            continue;
        }

        if (proc.second->info->GetSpellSpecific() == SPELL_SPECIFIC_ELEMENTAL_SHIELD) {
            Hurt(struck, attacker, proc.second->info, 150.0f + Of(struck).spellPower * 0.27f, SPELL_SCHOOL_MASK_NATURE, false);
        } else {
            Trigger(struck, proc.first, spell->IsPositive() ? static_cast<Unit*>(struck) : attacker);
        }
    }

    if (spent) {
        Refresh(struck);
    }

    float thorns = 0.0f;

    for (AuraEffect const* effect : struck->GetAuraEffectsByType(SPELL_AURA_DAMAGE_SHIELD)) {
        thorns += effect->amount;
    }

    if (thorns > 0.0f && !ranged && attacker->IsAlive()) {
        Hurt(struck, attacker, struck->GetAuraEffectsByType(SPELL_AURA_DAMAGE_SHIELD).front()->GetSpellInfo(), thorns, SPELL_SCHOOL_MASK_NATURE, false);
    }
}

// The blow that lands, of a weapon alone or of a spell with it.
void Strike(Player* attacker, Unit* victim, SpellInfo const* spell, float amount, int32 hand) {
    const bool certain = spell && spell->HasAttribute(SPELL_ATTR0_IMPOSSIBLE_DODGE_PARRY_BLOCK);
    Engage(attacker, victim);

    if (Avoids(attacker, victim, hand == 2, certain)) {
        Tell(PlayerbotFight::KIND_MISS, victim, attacker, spell ? spell->Id : 0);
        return;
    }

    const bool crit = roll_chance_f(18.0f + attacker->SumOf(SPELL_AURA_MOD_WEAPON_CRIT_PERCENT));

    if (hand != 2 && !spell && attacker->GetPowerType() == POWER_RAGE) {
        Reward(attacker, amount * 9.0f / 230.0f);
    }

    amount += victim->SumOf(hand == 2 ? SPELL_AURA_RANGED_ATTACK_POWER_ATTACKER_BONUS : SPELL_AURA_MELEE_ATTACK_POWER_ATTACKER_BONUS) / 14.0f * Of(attacker).pace[hand];
    Hurt(attacker, victim, spell, amount * (crit ? 2.0f : 1.0f), spell ? spell->SchoolMask : uint32(SPELL_SCHOOL_MASK_NORMAL), true);

    if (victim->IsAlive()) {
        for (AuraEffect const* effect : attacker->GetAuraEffectsByType(SPELL_AURA_DUMMY)) {
            if (effect->GetSpellInfo()->GetSpellSpecific() == SPELL_SPECIFIC_SEAL && effect->GetSpellInfo()->SpellIconID == 25 && hand == 0) {      // Righteousness
                Hurt(attacker, victim, effect->GetSpellInfo(), 45.0f + 12.0f * Of(attacker).pace[0], SPELL_SCHOOL_MASK_HOLY, false);
                break;
            }
        }
    }

    if (victim->IsAlive() && attacker->IsAlive()) {
        Procs(attacker, victim, hand == 2);
    }
}

// --- what a spell does ---

bool Behind(Unit const* attacker, Unit const* victim) { return !victim->HasInArc(float(M_PI), attacker); }

void Near(std::vector<Unit*>& all, Player* caster, Position const& at, float radius, bool enemies, bool self = true) {
    for (auto const& player : s_players) {
        if (player && player->IsAlive() && (player->team != caster->team) == enemies && (self || player.get() != caster) && player->GetExactDist(at) <= radius + player->reach) {
            all.push_back(player.get());
        }
    }
}

std::vector<Unit*> TargetsOf(Player* caster, SpellInfo const* spell, SpellEffectInfo const& effect, Unit* target, float const* at) {
    std::vector<Unit*> all;
    const Position own(caster->m_positionX, caster->m_positionY, caster->m_positionZ);
    const Position there = at ? Position(at[0], at[1], at[2]) : target ? Position(target->m_positionX, target->m_positionY, target->m_positionZ) : own;
    const float radius = effect.Radius > 0.0f ? effect.Radius : 10.0f;

    for (Targets kind : {effect.TargetB.target, effect.TargetA.target}) {
        switch (kind) {
            case TARGET_UNIT_SRC_AREA_ENEMY:
                Near(all, caster, own, radius, true);
                return all;
            case TARGET_UNIT_DEST_AREA_ENEMY:
            case TARGET_DEST_DYNOBJ_ENEMY:
                Near(all, caster, there, radius, true);
                return all;
            case TARGET_UNIT_CONE_ENEMY_24:
            case TARGET_UNIT_CONE_ENEMY_54:
            case TARGET_UNIT_CONE_ENEMY_104:
                Near(all, caster, own, radius, true);
                all.erase(std::remove_if(all.begin(), all.end(), [&](Unit* u) { return !caster->HasInArc(float(M_PI) * 0.6f, u); }), all.end());
                return all;
            case TARGET_UNIT_CASTER_AREA_PARTY:
            case TARGET_UNIT_SRC_AREA_PARTY:
            case TARGET_UNIT_SRC_AREA_ALLY:
            case TARGET_UNIT_CASTER_AREA_RAID:
                Near(all, caster, own, radius, false);
                return all;
            case TARGET_UNIT_DEST_AREA_ALLY:
            case TARGET_UNIT_DEST_AREA_PARTY:
            case TARGET_UNIT_LASTTARGET_AREA_PARTY:
                Near(all, caster, there, radius, false);
                return all;
            case TARGET_UNIT_TARGET_AREA_RAID_CLASS:
                Near(all, caster, there, std::max(30.0f, radius), false);
                all.erase(std::remove_if(all.begin(), all.end(), [&](Unit* u) { return target && u->GetClass() != target->GetClass(); }), all.end());
                return all;
            default:
                break;
        }
    }

    switch (effect.Effect) {
        case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
        case SPELL_EFFECT_APPLY_AREA_AURA_RAID:
        case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
            if (effect.Radius <= 0.0f) {
                break;
            }

            Near(all, caster, own, std::max(30.0f, radius), false);
            return all;
        default:
            break;
    }

    if (effect.TargetA.target == TARGET_UNIT_CASTER || (effect.TargetA.target == TARGET_UNIT_PET && effect.Effect == SPELL_EFFECT_DUMMY)) {
        all.push_back(caster);
    } else if (effect.TargetA.target != TARGET_UNIT_PET && target) {
        all.push_back(target);

        // From one to the next.
        if (effect.ChainTarget > 1) {
            std::vector<Unit*> others;
            Near(others, caster, there, 12.0f, target->team != caster->team);
            std::sort(others.begin(), others.end(), [&](Unit* a, Unit* b) { return target->team == caster->team ? a->GetHealthPct() < b->GetHealthPct() : a->GetExactDist(target) < b->GetExactDist(target); });

            for (Unit* other : others) {
                if (all.size() < effect.ChainTarget && other != target && !other->HasBreakableByDamageCrowdControlAura()) {
                    all.push_back(other);
                }
            }
        }
    }

    return all;
}

void Interrupt(Player* caster, Unit* target, SpellInfo const* spell) {
    for (uint32 type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL}) {
        Spell* cast = target->GetCurrentSpell(type);

        if (!cast || cast->m_spellInfo->PreventionType != SPELL_PREVENTION_TYPE_SILENCE) {
            continue;
        }

        const uint32 until = s_now + uint32(spell->Duration > 0 ? spell->Duration : 4000);

        for (int i = 0; i < 7; i++) {
            if (cast->m_spellInfo->SchoolMask & 1 << i) {
                target->history.schoolUntil[i] = until;
            }
        }

        StopCast(target, type, false);
    }
}

void Dispel(Player* caster, Unit* target, uint32 mask, int32 count) {
    DispelChargesList list;
    target->GetDispellableAuraList(caster, mask, list);

    for (int32 i = 0; i < std::max(1, count) && !list.empty(); i++) {
        const size_t which = urand(0, uint32(list.size() - 1));
        Aura* aura = list[which].GetAura();
        EndAura(aura);
        DispelMemory::Note(target, aura->caster, aura->GetId());
        list.erase(list.begin() + which);
    }

    Refresh(target);
}

void LeapTo(Player* who, Unit const* other, SpellInfo const* spell, float const (&to)[3], float speed) {
    const float way = who->GetExactDist(Position(to[0], to[1], to[2]));
    const float seconds = speed > 0.0f ? way / speed : 0.0f;
    s_events.push_back({PlayerbotFight::KIND_LEAP, SlotOf(who), SlotOf(other), int32(spell->Id), way, seconds, {to[0], to[1], to[2]}});
    StopTurn(who);
    who->m_positionX = to[0];
    who->m_positionY = to[1];
    who->m_positionZ = to[2];
}

void Judge(Player* caster, Unit* target) {
    Aura* seal = nullptr;

    for (auto const& aura : caster->auras) {
        if (!aura->ended && aura->info->GetSpellSpecific() == SPELL_SPECIFIC_SEAL) {
            seal = aura.get();
        }
    }

    if (!seal || !target) {
        return;
    }

    const bool command = seal->info->HasAura(SPELL_AURA_PROC_TRIGGER_SPELL) && seal->info->SpellIconID == 561;
    const bool strong = command || seal->info->SpellIconID == 25;
    float amount = strong ? frand(160.0f, 180.0f) + Of(caster).spellPower * 0.45f : 40.0f;
    amount *= command && target->HasUnitState(UNIT_STATE_STUNNED) ? 2.0f : 1.0f;
    SpellInfo const* spell = seal->info;
    EndAura(seal);
    Refresh(caster);
    Hurt(caster, target, spell, amount, SPELL_SCHOOL_MASK_HOLY, true);
}

void PutTotem(Player* caster, SpellInfo const* spell, SpellEffectInfo const& effect) {
    const int32 slot = effect.MiscValueB == 63 ? SUMMON_SLOT_TOTEM_FIRE : effect.MiscValueB == 81 ? SUMMON_SLOT_TOTEM_EARTH : effect.MiscValueB == 82 ? SUMMON_SLOT_TOTEM_WATER : effect.MiscValueB == 83 ? SUMMON_SLOT_TOTEM_AIR : -1;

    if (slot < 0) {
        return;
    }

    Fighter& self = Of(caster);
    self.totems[slot].reset(new Totem);
    Totem& totem = *self.totems[slot];
    totem.m_guid = ObjectGuid(uint64(3000 + SlotOf(caster) * MAX_SUMMON_SLOT + slot));
    totem.team = caster->team;
    totem.m_positionX = caster->m_positionX;
    totem.m_positionY = caster->m_positionY;
    totem.m_positionZ = caster->m_positionZ;
    caster->m_SummonSlot[slot] = totem.m_guid;
    self.totemUntil[slot] = s_now + uint32(spell->Duration > 0 ? spell->Duration : 60000);
    self.totemNext[slot] = s_now + 500;
    self.totemSpell[slot] = spell->Id;
}

// What a totem does goes by its name: the creature that does it is only in the realm's own tables.
void TickTotems(Player* caster) {
    Fighter& self = Of(caster);

    for (int32 slot = 0; slot < MAX_SUMMON_SLOT; slot++) {
        Totem* totem = self.totems[slot].get();

        if (!totem) {
            continue;
        }

        if (self.totemUntil[slot] <= s_now) {
            self.totems[slot].reset();
            caster->m_SummonSlot[slot].Clear();
            continue;
        }

        if (self.totemNext[slot] > s_now) {
            continue;
        }

        SpellInfo const* spell = sSpellMgr->GetSpellInfo(self.totemSpell[slot]);
        self.totemNext[slot] = s_now + 2000;
        std::vector<Unit*> near;
        auto named = [&](char const* part) { return spell->Name.find(part) != std::string::npos; };

        if (named("Healing Stream") || named("Mana Spring")) {
            Near(near, caster, *totem, 20.0f, false);

            for (Unit* unit : near) {
                if (named("Mana")) {
                    unit->power[POWER_MANA] = std::min(unit->powerMost[POWER_MANA], unit->power[POWER_MANA] + 10);
                } else {
                    Heal(caster, unit, spell, 25.0f);
                }
            }
        } else if (named("Tremor") || named("Cleansing")) {
            self.totemNext[slot] = s_now + 4000;
            Near(near, caster, *totem, 30.0f, false);

            for (Unit* unit : near) {
                EndAuras(unit, [&](Aura* a) { return !a->info->IsPositive() && (named("Tremor") ? a->info->HasAura(SPELL_AURA_MOD_FEAR) : a->info->Dispel == uint32(named("Poison") ? DISPEL_POISON : DISPEL_DISEASE)); });
            }
        } else if (named("Earthbind")) {
            self.totemNext[slot] = s_now + 3000;
            Near(near, caster, *totem, 10.0f, true);

            for (Unit* unit : near) {
                Trigger(caster, 3600, unit);
            }
        } else if (named("Searing") || named("Magma") || named("Fire Nova")) {
            const bool one = named("Searing");
            Near(near, caster, *totem, one ? 20.0f : 8.0f, true);
            std::sort(near.begin(), near.end(), [&](Unit* a, Unit* b) { return a->GetExactDist(totem) < b->GetExactDist(totem); });

            for (size_t i = 0; i < near.size() && (!one || !i); i++) {
                if (!near[i]->HasStealthAura() && !near[i]->HasBreakableByDamageCrowdControlAura()) {
                    Hurt(caster, near[i], spell, named("Nova") ? 420.0f : one ? 55.0f : 75.0f, SPELL_SCHOOL_MASK_FIRE, false);
                }
            }

            if (named("Nova")) {
                self.totemUntil[slot] = s_now;
            }
        }
    }
}

// What the tables do not tell: spells that the server has a function for.
void Dummy(Player* caster, SpellInfo const* spell, SpellEffectInfo const& effect, Unit* target, int32 combo) {
    auto named = [&](char const* name) { return spell->Name == name; };

    if (named("Soul Link")) {
        if (SpellInfo const* link = sSpellMgr->GetSpellInfo(25228)) {
            AddAura(caster, link, 3, caster, 0, true);
        }
    } else if (named("Execute") && target) {
        const int32 rage = caster->power[POWER_RAGE];
        caster->power[POWER_RAGE] = 0;
        Strike(caster, target, spell, effect.CalcValue(caster) + rage / RAGE * 15.0f, 0);
    } else if (named("Eviscerate") && target) {
        // Its damage is in the other effect.
    } else if (named("Bloodthirst") && target) {
        Strike(caster, target, spell, Of(caster).attackPower * 0.45f, 0);
    } else if (named("Holy Shock") && target) {
        if (target->team == caster->team) {
            Heal(caster, target, spell, 380.0f + Of(caster).healPower * 0.43f);
        } else {
            Hurt(caster, target, spell, 380.0f + Of(caster).spellPower * 0.43f, SPELL_SCHOOL_MASK_HOLY, true);
        }
    } else if (named("Life Tap")) {
        const int32 amount = std::min(caster->health - 1, 424);
        caster->health -= amount;
        caster->power[POWER_MANA] = std::min(caster->powerMost[POWER_MANA], caster->power[POWER_MANA] + amount + int32(Of(caster).spellPower * 0.4f));
        Tell(PlayerbotFight::KIND_HURT, caster, caster, spell->Id, float(amount));
    } else if (named("Last Stand")) {
        Heal(caster, caster, spell, caster->healthMost * 0.3f);
    } else if (named("Preparation") || named("Cold Snap") || named("Readiness")) {
        for (auto it = caster->history.until.begin(); it != caster->history.until.end();) {
            SpellInfo const* other = sSpellMgr->GetSpellInfo(it->first);
            const bool frees = other && other != spell && other->SpellFamilyName == spell->SpellFamilyName && (!named("Cold Snap") || (other->SchoolMask & SPELL_SCHOOL_MASK_FROST));
            it = frees ? caster->history.until.erase(it) : std::next(it);
        }

        caster->history.categoryUntil.clear();
    } else if (named("Enrage") || named("Outmaneuver")) {
        // Nothing to be seen of it.
    } else if (named("Silence") && target) {
        Interrupt(caster, target, spell);
    } else if (named("Swiftmend") && target) {
        for (auto const& aura : target->auras) {
            if (!aura->ended && aura->info->SpellFamilyName == SPELLFAMILY_DRUID && aura->info->HasAura(SPELL_AURA_PERIODIC_HEAL)) {
                Heal(caster, target, spell, 900.0f + Of(caster).healPower * 0.8f);
                EndAura(aura.get());
                Refresh(target);
                break;
            }
        }
    }
}

void Hit(Player* caster, SpellInfo const* spell, Unit* target, int32 combo, bool triggered, float const* at) {
    // Casts of a wrapper are casts of what it wraps.
    if (auto inner = s_wrapped.find(spell->Id); inner != s_wrapped.end()) {
        if (SpellInfo const* other = sSpellMgr->GetSpellInfo(inner->second)) {
            Hit(caster, other, target, combo, true, at);
        }

        return;
    }

    if (spell->Name == "Judgement") {
        Judge(caster, target);
        return;
    }

    const bool ranged = spell->IsRangedWeaponSpell();
    const bool melee = !ranged && (spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE);
    const bool hostile = target && target->team != caster->team;

    if (hostile) {
        Engage(caster, target);

        if (target->IsImmunedToSpell(spell, caster)) {
            return;
        }
    }

    std::map<Unit*, uint32> auras;
    std::vector<Unit*> avoided;
    bool leaves = false;

    // Weapon damage is made up of several effects, and lands once.
    float flat = 0.0f;
    float share = 1.0f;
    SpellEffectInfo const* weapon = nullptr;

    for (SpellEffectInfo const& effect : spell->_effects) {
        switch (effect.Effect) {
            case SPELL_EFFECT_WEAPON_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
            case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                flat += effect.CalcValue(caster) + effect.PointsPerComboPoint * combo;
                weapon = &effect;
                break;
            case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
                share *= effect.CalcValue(caster) * 0.01f;
                weapon = &effect;
                break;
            default:
                break;
        }
    }

    if (weapon) {
        for (Unit* unit : TargetsOf(caster, spell, *weapon, target, at)) {
            if (unit->team == caster->team || !unit->IsAlive()) {
                continue;
            }

            const size_t before = s_events.size();
            Strike(caster, unit, spell, caster->Modified(spell, SPELLMOD_DAMAGE, (Blow(caster, ranged ? 2 : 0) + flat) * share), ranged ? 2 : 0);

            if (std::any_of(s_events.begin() + before, s_events.end(), [&](Event const& e) { return e.kind == PlayerbotFight::KIND_MISS && e.who == SlotOf(unit); })) {
                avoided.push_back(unit);
            }
        }
    } else if (melee && hostile && Avoids(caster, target, false, spell->HasAttribute(SPELL_ATTR0_IMPOSSIBLE_DODGE_PARRY_BLOCK))) {
        Tell(PlayerbotFight::KIND_MISS, target, caster, spell->Id);
        return;
    } else if (!melee && !ranged && hostile && !triggered && roll_chance_f(4.0f)) {
        Tell(PlayerbotFight::KIND_MISS, target, caster, spell->Id);
        return;
    }

    const bool crit = roll_chance_f(caster->Modified(spell, SPELLMOD_CRITICAL_CHANCE, 10.0f));
    const float coefficient = (spell->IsTargetingArea() ? 0.33f : 1.0f) * std::clamp(spell->CastTime ? spell->CastTime * 0.001f : 1.5f, 1.5f, 3.5f) / 3.5f;

    for (uint8 i = 0; i < MAX_SPELL_EFFECTS; i++) {
        SpellEffectInfo const& effect = spell->_effects[i];

        if (!effect.IsEffect() || !caster->IsAlive()) {
            continue;
        }

        if (effect.Effect == SPELL_EFFECT_PERSISTENT_AREA_AURA) {
            leaves = true;
            continue;
        }

        if (effect.Effect == SPELL_EFFECT_SUMMON) {
            PutTotem(caster, spell, effect);
            continue;
        }

        if (effect.Effect == SPELL_EFFECT_SUMMON_OBJECT_SLOT1) {
            s_grounds.erase(std::remove_if(s_grounds.begin(), s_grounds.end(), [&](Ground const& g) { return g.trap && g.from == SlotOf(caster); }), s_grounds.end());
            s_grounds.push_back({spell->Id, SlotOf(caster), {caster->m_positionX, caster->m_positionY, caster->m_positionZ}, s_now + 60000, s_now + 1500, true});
            continue;
        }

        const float value = effect.CalcValue(caster) + effect.PointsPerComboPoint * combo;

        for (Unit* unit : TargetsOf(caster, spell, effect, target, at)) {
            if (!unit->IsAlive() || std::find(avoided.begin(), avoided.end(), unit) != avoided.end()) {
                continue;
            }

            const bool enemy = unit->team != caster->team;

            if (effect.IsAura()) {
                if (enemy == !spell->IsPositive() || unit == caster) {
                    auras[unit] |= 1u << i;
                }

                continue;
            }

            switch (effect.Effect) {
                case SPELL_EFFECT_SCHOOL_DAMAGE:
                    if (enemy) {
                        float amount = value * (effect.DieSides > 1 ? frand(0.95f, 1.05f) : 1.0f) + HealFactor(caster, spell, coefficient, false);
                        amount += melee || ranged ? Of(caster).attackPower * (combo ? 0.03f * combo : 0.1f) : 0.0f;
                        amount = caster->Modified(spell, SPELLMOD_DAMAGE, amount);
                        Hurt(caster, unit, spell, amount * (crit ? 1.6f : 1.0f), spell->SchoolMask, true);
                    }
                    break;
                case SPELL_EFFECT_HEALTH_LEECH:
                    if (enemy) {
                        Hurt(caster, unit, spell, value + HealFactor(caster, spell, 0.2f, false), spell->SchoolMask, true);
                        Heal(caster, caster, spell, value);
                    }
                    break;
                case SPELL_EFFECT_HEAL:
                    if (!enemy && spell->Name != "Swiftmend") {
                        Heal(caster, unit, spell, caster->Modified(spell, SPELLMOD_DAMAGE, value + HealFactor(caster, spell, coefficient, true)) * (crit ? 1.5f : 1.0f));
                    }
                    break;
                case SPELL_EFFECT_HEAL_MAX_HEALTH:
                    Heal(caster, unit, spell, float(caster->healthMost));
                    break;
                case SPELL_EFFECT_ENERGIZE: {
                    const int32 power = std::clamp(effect.MiscValue, 0, int32(MAX_POWERS) - 1);
                    unit->power[power] = std::min(unit->powerMost[power], unit->power[power] + int32(value));
                    break;
                }
                case SPELL_EFFECT_POWER_BURN:
                    if (enemy) {
                        const int32 burned = std::min(unit->power[POWER_MANA], int32(value));
                        unit->power[POWER_MANA] -= burned;
                        Hurt(caster, unit, spell, burned * 0.5f, spell->SchoolMask, true);
                    }
                    break;
                case SPELL_EFFECT_DISPEL:
                    Dispel(caster, unit, SpellInfo::GetDispelMask(DispelType(effect.MiscValue)), effect.CalcValue(caster));
                    break;
                case SPELL_EFFECT_DISPEL_MECHANIC:
                    break;
                case SPELL_EFFECT_INTERRUPT_CAST:
                    if (enemy) {
                        Interrupt(caster, unit, spell);
                    }
                    break;
                case SPELL_EFFECT_ADD_COMBO_POINTS:
                    if (enemy) {
                        caster->combo = std::min(5, (caster->comboTarget == unit->GetGUID() ? caster->combo : 0) + std::max(1, int32(value)));
                        caster->comboTarget = unit->GetGUID();
                    }
                    break;
                case SPELL_EFFECT_CHARGE: {
                    const float angle = unit->GetAbsoluteAngle(caster);
                    const float gap = unit->reach + 1.0f;
                    const float to[3] = {unit->m_positionX + std::cos(angle) * gap, unit->m_positionY + std::sin(angle) * gap, unit->m_positionZ};
                    LeapTo(caster, unit, spell, to, 25.0f);
                    break;
                }
                case SPELL_EFFECT_LEAP: {
                    float to[3];
                    s_source->Leap({caster->m_positionX, caster->m_positionY, caster->m_positionZ}, caster->m_orientation, 20.0f, to);
                    LeapTo(caster, nullptr, spell, to, 0.0f);
                    EndAuras(caster, [](Aura* a) { return !a->info->IsPositive() && (a->info->HasAura(SPELL_AURA_MOD_STUN) || a->info->HasAura(SPELL_AURA_MOD_ROOT)); });
                    break;
                }
                case SPELL_EFFECT_SANCTUARY:
                    caster->combatUntil = 0;
                    break;
                case SPELL_EFFECT_TRIGGER_SPELL:
                    Trigger(caster, effect.TriggerSpell, enemy || unit != caster ? unit : target ? target : caster);
                    break;
                case SPELL_EFFECT_DUMMY:
                    Dummy(caster, spell, effect, unit, combo);
                    break;
                default:
                    break;
            }
        }
    }

    for (auto const& [unit, mask] : auras) {
        if (unit->IsAlive()) {
            AddAura(caster, spell, mask, unit, combo, triggered);
        }
    }

    if (leaves) {
        const Position where = at ? Position(at[0], at[1], at[2]) : target && spell->_effects[0].TargetA.target != TARGET_DEST_CASTER ? Position(*target) : Position(*caster);
        s_grounds.push_back({spell->Id, SlotOf(caster), {where.m_positionX, where.m_positionY, where.m_positionZ}, s_now + uint32(spell->Duration > 0 ? spell->Duration : 8000), s_now + 1000, false});
    }
}

int32 s_depth = 0;

void Trigger(Player* caster, uint32 id, Unit* target) {
    SpellInfo const* spell = id ? sSpellMgr->GetSpellInfo(id) : nullptr;

    if (!spell || s_depth > 3) {
        return;
    }

    s_depth++;
    Tell(PlayerbotFight::KIND_LAND, target ? target : caster, caster, id);
    Hit(caster, spell, target, 0, true);
    s_depth--;
}

// --- casting ---

// From nearer than this it cannot be used on an enemy. A shot's own range begins where the reach of a blow ends, as on
// the realm (Spell::GetMinMaxRange): 3 yards in the table are 8 on the field, and between 5 and 8 a hunter can do neither.
float Nearest(Player* self, Unit* target, SpellInfo const* spell) {
    return spell->GetMinRange() + (spell->Range.Flags & SPELL_RANGE_RANGED ? self->GetMeleeRange(target) : 0.0f);
}

char const* Refuses(Player* self, SpellInfo const* spell, Unit* target) {
    if (!self->IsAlive()) {
        return "dead";
    }

    if (self->HasUnitState(UNIT_STATE_STUNNED) && !spell->HasAttribute(SPELL_ATTR5_USABLE_WHILE_STUNNED) && !spell->HasEffect(SPELL_EFFECT_LEAP) && !spell->HasAura(SPELL_AURA_SCHOOL_IMMUNITY)) {
        return "stunned";
    }

    if ((self->HasUnitState(UNIT_STATE_FLEEING) && !spell->HasAttribute(SPELL_ATTR5_USABLE_WHILE_FEARED) && !spell->HasAura(SPELL_AURA_MECHANIC_IMMUNITY))
        || (self->HasUnitState(UNIT_STATE_CONFUSED) && !spell->HasAttribute(SPELL_ATTR5_USABLE_WHILE_CONFUSED) && !spell->HasAura(SPELL_AURA_MOD_SHAPESHIFT))) {
        return "out of its mind";
    }

    if (spell->PreventionType == SPELL_PREVENTION_TYPE_SILENCE && (self->HasUnitFlag(UNIT_FLAG_SILENCED) || self->history.IsSchoolLocked(spell->GetSchoolMask()))) {
        return "silenced";
    }

    if (spell->PreventionType == SPELL_PREVENTION_TYPE_PACIFY && self->HasUnitFlag(UNIT_FLAG_PACIFIED)) {
        return "pacified";
    }

    if (self->history.HasGlobalCooldown(spell)) {
        return "global cooldown";
    }

    if (self->history.HasCooldown(spell->Id)) {
        return "cooldown";
    }

    if (self->IsNonMeleeSpellCast(false, false, true) && !spell->IsNextMeleeSwingSpell() && !spell->IsAutoRepeatRangedSpell()) {
        return "casting";
    }

    if (spell->CheckShapeshift(self->shapeForm) != SPELL_CAST_OK) {
        return "form";
    }

    const int32 cost = spell->CalcPowerCost(self, spell->GetSchoolMask());

    if (spell->PowerType == POWER_HEALTH ? self->health <= cost : self->GetPower(spell->PowerType) < cost) {
        return "power";
    }

    if (spell->HasAttribute(SPELL_ATTR0_ONLY_STEALTHED) && !self->HasStealthAura()) {
        return "not stealthed";
    }

    if (spell->HasAttribute(SPELL_ATTR0_CANT_USED_IN_COMBAT) && self->IsInCombat()) {
        return "in combat";
    }

    if (!self->HasAuraState(AuraStateType(spell->CasterAuraState)) || (spell->NeedsComboPoints() && (!target || !self->GetComboPoints(target)))) {
        return "state";
    }

    if (!target || target == self) {
        return nullptr;
    }

    if (!target->IsAlive() || (spell->TargetAuraState && !target->HasAuraState(AuraStateType(spell->TargetAuraState), spell, self))) {
        return "target state";
    }

    const bool positive = target->team == self->team;
    const float most = spell->GetMaxRange(positive);
    const float way = self->GetExactDist(target);

    if (spell->Range.Flags & SPELL_RANGE_MELEE || most <= 5.5f) {
        if (most > 0.0f && !self->IsWithinMeleeRange(target)) {
            return "range";
        }
    } else if (way > most + self->reach + target->reach || (!positive && way < Nearest(self, target, spell))) {
        return "range";
    }

    if (!self->IsWithinLOSInMap(target)) {
        return "sight";
    }

    if (spell->HasAttribute(SPELL_ATTR0_CU_REQ_CASTER_BEHIND_TARGET) && !Behind(self, target)) {
        return "front";
    }

    return nullptr;
}

void StartCooldown(Player* self, SpellInfo const* spell) {
    auto time = [&](uint32 own) { return s_now + uint32(std::max(0.0f, self->Modified(spell, SPELLMOD_COOLDOWN, float(own)))); };

    if (spell->RecoveryTime) {
        self->history.until[spell->Id] = time(spell->RecoveryTime);
    }

    if (spell->Category && spell->CategoryRecoveryTime) {
        self->history.categoryUntil[spell->Category] = time(spell->CategoryRecoveryTime);
    }
}

// After a cast the executor of the server's bots keeps them from a few things for a while (PlayerbotPvpClassActions.cpp).
void Restrain(Player* self, SpellInfo const* spell, Unit* target) {
    using playerbot::PvpClassActions;
    using std::chrono::seconds;
    auto is = [first = spell->GetFirstRankSpell()](uint32 id) {
        SpellInfo const* other = sSpellMgr->GetSpellInfo(id);
        return other && other->GetFirstRankSpell() == first;
    };

    for (uint32 id : {3034, 11719, 11713}) {
        if (is(id)) {
            self->history.until[spell->Id] = s_now + 12000;
        }
    }

    if (is(12323)) {
        self->history.until[spell->Id] = s_now + 8000;
    }

    if (is(9898)) {
        PvpClassActions::RegisterCasterSpellCooldown(self, 9898, seconds(10));
    }

    if (target && (is(11719) || is(11713))) {
        PvpClassActions::RegisterWarlockCurseTargetCooldown(self, target, spell->Id, seconds(12));
    }

    if (is(6940)) {
        PvpClassActions::RegisterCasterSpellCooldown(self, kPlayerbotHandOfSacrificeCooldownToken, seconds(10));
    }

    if (is(32593)) {
        PvpClassActions::RegisterCasterSpellCooldown(self, 32593, seconds(12));
    }

    if (is(kDruidCasterFaerieFireSpellId)) {
        PvpClassActions::RegisterCasterSpellCooldown(self, kDruidCasterFaerieFireSpellId, seconds(10));
    }

    if (is(112826)) {
        self->history.until[spell->Id] = s_now + 15000;
    }

    if (spell->Id == 89152 && !spell->CategoryRecoveryTime) {       // the realm keeps this one's in its own tables
        self->history.until[spell->Id] = s_now + 240000;
    }

    if (spell->HasEffect(SPELL_EFFECT_DISPEL)) {
        const TargetMode mode = !target || target == self ? TargetMode::Self : target->team == self->team ? TargetMode::Ally : TargetMode::Enemy;

        if (!playerbot::PvpCore::IsDispelThrottleExempt(self, spell->Id, mode, target)) {
            PvpClassActions::RegisterCasterSpellCooldown(self, kPlayerbotDispelCooldownToken, seconds(8));
        }
    }
}

// An aura that changes the next spell has done so.
void Spend(Player* self, SpellInfo const* spell) {
    EndAuras(self, [&](Aura* aura) {
        for (AuraEffect const& effect : aura->effects) {
            SpellEffectInfo const& info = aura->info->_effects[effect.index];

            if (aura->info->ProcCharges && (info.IsAura(SPELL_AURA_ADD_FLAT_MODIFIER) || info.IsAura(SPELL_AURA_ADD_PCT_MODIFIER)) && SpellModifier{aura->info, effect.index}.Affects(spell)) {
                return --aura->charges <= 0;
            }
        }

        return false;
    });
}

void Go(Player* self, SpellInfo const* spell, Unit* target) {
    const int32 cost = spell->CalcPowerCost(self, spell->GetSchoolMask());
    const int32 combo = spell->NeedsComboPoints() && target ? self->GetComboPoints(target) : 0;

    if (spell->PowerType == POWER_HEALTH) {
        self->health = std::max(1, self->health - cost);
    } else if (cost > 0 && spell->Name != "Execute") {
        self->power[spell->PowerType] -= cost;
        Of(self).lastCost = spell->PowerType == POWER_MANA ? s_now : Of(self).lastCost;
    }

    if (spell->NeedsComboPoints()) {
        self->combo = 0;
        self->comboTarget.Clear();
    }

    StartCooldown(self, spell);
    Restrain(self, spell, target);

    if (!spell->HasAttribute(SPELL_ATTR1_NOT_BREAK_STEALTH) && !spell->HasAura(SPELL_AURA_MOD_STEALTH)) {
        EndAuras(self, [](Aura* a) { return a->info->HasAura(SPELL_AURA_MOD_STEALTH); });
    }

    EndByFlag(self, AURA_INTERRUPT_FLAG_CAST, spell->Id);
    const bool other = target && target != self;
    const float way = other ? self->GetExactDist(target) : 0.0f;
    Tell(PlayerbotFight::KIND_GO, self, other ? target : nullptr, spell->Id);

    if (spell->Speed > 0.0f && other && way > 2.0f) {
        const float seconds = way / spell->Speed;
        Tell(PlayerbotFight::KIND_THROW, self, target, spell->Id, 0.0f, seconds);
        s_missiles.push_back({spell->Id, SlotOf(self), SlotOf(target), s_now + uint32(seconds * 1000.0f), combo, false});
        Engage(self, target);
        Spend(self, spell);
        return;
    }

    if (spell->IsChanneled()) {
        Spell& cast = self->spells[CURRENT_CHANNELED_SPELL];
        cast.m_spellInfo = spell;
        cast.m_targets.unit = target ? target->GetGUID() : ObjectGuid::Empty;
        cast.state = SPELL_STATE_CASTING;
        cast.castTime = cast.left = std::max(1000, spell->Duration);
        Tell(PlayerbotFight::KIND_CAST, self, other ? target : nullptr, spell->Id, 1.0f, cast.left * 0.001f);
    }

    if (other) {
        Tell(PlayerbotFight::KIND_LAND, target, self, spell->Id);
    }

    Hit(self, spell, target, combo, false);
    Spend(self, spell);
}

// --- turning round ---

// Of running.
float SpeedOf(Unit const* unit) { return std::max(0.2f, 1.0f + (unit->MostOf(SPELL_AURA_MOD_INCREASE_SPEED) + unit->LeastOf(SPELL_AURA_MOD_DECREASE_SPEED)) * 0.01f); }

void AimAt(Player* self, Unit const* target, uint32 time) {
    Of(self).aim = SlotOf(target);
    Of(self).aimUntil = s_now + time;
}

// How far a cone in front of the caster reaches, 0 for any other spell.
float ConeReach(SpellInfo const* spell) {
    float reach = 0.0f;

    for (SpellEffectInfo const& effect : spell->_effects) {
        for (Targets kind : {effect.TargetA.target, effect.TargetB.target}) {
            if (effect.Radius > 0.0f && (kind == TARGET_UNIT_CONE_ENEMY_24 || kind == TARGET_UNIT_CONE_ENEMY_54 || kind == TARGET_UNIT_CONE_ENEMY_104)) {
                reach = reach > 0.0f ? std::min(reach, effect.Radius) : effect.Radius;
            }
        }
    }

    return reach;
}

// Marks, curses and most of what hurts over time go out whichever way the caster looks.
bool NeedsTargetInFront(SpellInfo const* spell) {
    return (spell->FacingCasterFlags & 1) || spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE || ConeReach(spell) > 0.0f
        || (spell->SpellFamilyName == SPELLFAMILY_PALADIN && ((spell->SpellFamilyFlags[0] & 0x00200000) || (spell->SpellFamilyFlags[1] & 0x00010000)));     // Holy Shock
}

// Whether it can jump, turn to somebody behind it, cast and run on.
playerbot::JumpTurn::Outcome CheckJump(Player const* self, Unit const* target, PvpClassSpellContext const* context, SpellInfo const* spell) {
    using playerbot::JumpTurn::Outcome;

    if (!self || !target || !spell || !self->IsAlive() || !NeedsTargetInFront(spell) || spell->CastTime > 0 || spell->IsChanneled() || spell->IsAutoRepeatRangedSpell() || spell->IsNextMeleeSwingSpell()) {
        return Outcome::NotApplicable;
    }

    const float cone = ConeReach(spell);

    // A kick does not wait.
    if (cone <= 0.0f && (spell->HasEffect(SPELL_EFFECT_INTERRUPT_CAST) || (context && playerbot::PvpCore::IsInterruptPressDecision(self, *context)))) {
        return Outcome::NotApplicable;
    }

    for (SpellEffects effect : {SPELL_EFFECT_LEAP, SPELL_EFFECT_JUMP, SPELL_EFFECT_JUMP_DEST, SPELL_EFFECT_LEAP_BACK, SPELL_EFFECT_CHARGE, SPELL_EFFECT_CHARGE_DEST}) {
        if (spell->HasEffect(effect)) {
            return Outcome::NotApplicable;
        }
    }

    Fighter const& mine = Of(self);

    if (mine.turn.spell) {
        return Outcome::NoRoom;
    }

    if (!self->walks || self->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING)) {
        return Outcome::NotApplicable;
    }

    const float speed = RUNS * SpeedOf(self);
    const float flight = speed * JUMP_LASTS * 0.001f;

    // On the realm the blows of who runs away go out backwards. Here they are to be seen.
    if (spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE) {
        const float way = self->GetExactDist2d(target) + (target->walks ? 0.0f : speed * 0.25f);
        return way > self->GetMeleeRange(target) - 0.2f ? Outcome::NotApplicable : mine.room < flight ? Outcome::NoRoom : Outcome::Started;
    }

    if (mine.room < flight) {
        return Outcome::NoRoom;
    }

    // It casts about a third of the way through.
    const float x = self->m_positionX + std::cos(self->m_orientation) * flight * 0.35f;
    const float y = self->m_positionY + std::sin(self->m_orientation) * flight * 0.35f;
    const float way = target->GetExactDist2d(x, y);
    const float most = cone > 0.0f ? cone + target->reach : playerbot::PvpCore::SpellMaxRange(self, spell);
    const float least = Nearest(const_cast<Player*>(self), const_cast<Unit*>(target), spell);
    return way > most - 1.5f || (least > 0.0f && way < least + 0.5f) ? Outcome::NoRoom : Outcome::Started;
}

// Nothing leaves anybody's back: a spell that needs its target in front is cast in a jump by who runs away from it, and
// otherwise it stops and turns (PlayerbotPvpClassActions.cpp). Null if it looks there already.
char const* Faces(Player* self, SpellInfo const* spell, Unit* target, PvpClassSpellContext const* context) {
    using playerbot::JumpTurn::Outcome;
    Fighter& mine = Of(self);

    if (!target || target->team == self->team || SlotOf(target) < 0 || !NeedsTargetInFront(spell) || self->HasInArc(playerbot::JumpTurn::FacingArc(spell), target)) {
        return nullptr;
    }

    if (mine.turn.spell) {
        return "facing";
    }

    if (self->walks) {
        switch (CheckJump(self, target, context, spell)) {
            case Outcome::Started:
                mine.turn.spell = spell->Id;
                mine.turn.target = target->GetGUID();
                mine.turn.began = s_now;
                self->jumps = true;
                Tell(PlayerbotFight::KIND_JUMP, self, target, spell->Id, 0.0f, JUMP_LASTS * 0.001f);
                return "turns";
            case Outcome::NoRoom:
                // The way straightens out soon, as a rule.
                if (mine.waitedForRoom <= s_now) {
                    mine.waitsForRoom = s_now + ROOM_WAIT;
                    mine.waitedForRoom = s_now + ROOM_MEMORY;
                }

                if (mine.waitsForRoom > s_now) {
                    return "room";
                }
                break;
            default:
                // It would be out of reach before it has turned round.
                if (spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE) {
                    return "back";
                }
                break;
        }
    }

    AimAt(self, target, 700);
    return "facing";
}

char const* Cast(Player* self, SpellInfo const* spell, Unit* target, PvpClassSpellContext const* context = nullptr) {
    // Out of a form that is in the way, but only when the spell could go at once.
    if (self->shapeForm && (self->GetClass() == CLASS_DRUID || self->GetClass() == CLASS_SHAMAN) && spell->Id != 82419 && !self->history.HasCooldown(spell->Id) && !self->history.HasGlobalCooldown(spell)
        && !self->IsNonMeleeSpellCast(false, false, true) && !self->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_FLEEING | UNIT_STATE_CONFUSED) && !spell->HasAura(SPELL_AURA_MOD_SHAPESHIFT)
        && spell->CheckShapeshift(self->shapeForm) != SPELL_CAST_OK && spell->CheckShapeshift(0) == SPELL_CAST_OK) {
        EndAuras(self, [](Aura* a) { return a->info->HasAura(SPELL_AURA_MOD_SHAPESHIFT); });
    }

    if (char const* why = Refuses(self, spell, target)) {
        return why;
    }

    if (target && target->team != self->team) {
        self->target = target->GetGUID();

        if (!spell->HasAttribute(SPELL_ATTR0_STOP_ATTACK_TARGET)) {
            self->victim = target->GetGUID();
        }
    }

    if (spell->IsAutoRepeatRangedSpell()) {
        Spell& repeat = self->spells[CURRENT_AUTOREPEAT_SPELL];
        repeat.m_spellInfo = spell;
        repeat.m_targets.unit = target ? target->GetGUID() : ObjectGuid::Empty;
        repeat.state = SPELL_STATE_CASTING;
        Of(self).shot = std::max(Of(self).shot, 0.5f);
        return nullptr;
    }

    if (spell->IsNextMeleeSwingSpell()) {
        Spell& next = self->spells[CURRENT_MELEE_SPELL];
        next.m_spellInfo = spell;
        next.m_targets.unit = target ? target->GetGUID() : ObjectGuid::Empty;
        next.state = SPELL_STATE_PREPARING;
        return nullptr;
    }

    const int32 time = int32(self->ModSpellCastTime(spell, int32(spell->CalcCastTime())));
    const bool still = time > 0 || (spell->IsChanneled() && !spell->IsMoveAllowedChannel());
    char const* why = still && Of(self).turn.spell ? "jumping" : still && self->walks ? "walking" : Faces(self, spell, target, context);

    if (why && !strcmp(why, "turns")) {
        return nullptr;
    }

    if (why && (!strcmp(why, "walking") || (!strcmp(why, "facing") && !Of(self).turn.spell))) {
        Pending& pending = Of(self).pending;

        if (pending.spell != spell->Id) {
            pending.spell = spell->Id;
            pending.target = target ? target->GetGUID() : self->GetGUID();
            pending.until = s_now + 900;
        }

        if (target && target != self) {
            AimAt(self, target, 700);
        }
    }

    if (why) {
        return why;
    }

    if (spell->StartRecoveryTime) {
        self->history.globalUntil = s_now + spell->StartRecoveryTime;
    }

    if (time <= 0) {
        Go(self, spell, target);
        return nullptr;
    }

    Spell& cast = self->spells[CURRENT_GENERIC_SPELL];
    cast.m_spellInfo = spell;
    cast.m_targets.unit = target ? target->GetGUID() : ObjectGuid::Empty;
    cast.state = SPELL_STATE_PREPARING;
    cast.castTime = cast.left = time;

    if (!spell->HasAttribute(SPELL_ATTR1_NOT_BREAK_STEALTH)) {
        EndAuras(self, [](Aura* a) { return a->info->HasAura(SPELL_AURA_MOD_STEALTH); });
    }

    Tell(PlayerbotFight::KIND_CAST, self, target != self ? target : nullptr, spell->Id, 0.0f, time * 0.001f);
    return nullptr;
}

// It stands still and has turned round, or it has given that up.
void TickPending(Player* self) {
    Fighter& mine = Of(self);

    if (!mine.pending.spell || self->walks) {
        mine.pending = mine.pending.until > s_now ? mine.pending : Pending();
        return;
    }

    SpellInfo const* spell = sSpellMgr->GetSpellInfo(mine.pending.spell);
    Unit* target = UnitOf(mine.pending.target);
    char const* why = target && mine.pending.until > s_now ? Cast(self, spell, target) : "too late";

    if (!why || strcmp(why, "facing")) {
        mine.pending = Pending();
    }
}

// In the air: it casts as soon as it looks there.
void TickTurn(Player* self) {
    Fighter& mine = Of(self);
    Turn& turn = mine.turn;

    if (!turn.spell) {
        return;
    }

    const uint32 since = s_now - turn.began;

    if (since >= JUMP_LASTS || self->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING)) {
        turn = Turn();
        self->jumps = false;
        return;
    }

    if (turn.cast || since < JUMP_TURNS) {
        return;
    }

    Unit* target = UnitOf(turn.target);

    if (!target || !target->IsAlive() || since >= JUMP_GIVES_UP) {
        turn.cast = s_now;
    } else if (self->HasInArc(0.6f, target)) {
        turn.cast = s_now;
        char const* why = Cast(self, sSpellMgr->GetSpellInfo(turn.spell), target);
        mine.thought += why ? std::string(", in the air refused: ") + why : std::string(", in the air done");
    }
}

// --- one slice of time ---

void TickAuras(Player* self) {
    bool ended = false;

    // By index: what a tick does may put further auras on.
    for (size_t i = 0; i < self->auras.size() && self->IsAlive(); i++) {
        Aura* aura = self->auras[i].get();

        if (aura->ended) {
            continue;
        }

        Player* caster = At(int32(aura->caster.GetRawValue()) - 1);

        for (uint8 k = 0; k < MAX_SPELL_EFFECTS && !aura->ended && self->IsAlive(); k++) {
            SpellEffectInfo const& effect = aura->info->_effects[k];
            AuraEffect& state = aura->effects[k];

            if (!effect.IsAura() || !effect.Amplitude || !caster || !state.toTick) {
                continue;
            }

            state.toTick -= SLICE * 0.001f;

            if (state.toTick > 0.001f) {
                continue;
            }

            state.toTick += effect.Amplitude * 0.001f;

            switch (effect.ApplyAuraName) {
                case SPELL_AURA_PERIODIC_DAMAGE:
                    Hurt(caster, self, aura->info, float(state.amount), aura->info->SchoolMask, false);
                    break;
                case SPELL_AURA_PERIODIC_LEECH:
                    Hurt(caster, self, aura->info, float(state.amount), aura->info->SchoolMask, false);
                    Heal(caster, caster, aura->info, float(state.amount));
                    break;
                case SPELL_AURA_PERIODIC_HEAL:
                    Heal(caster, self, aura->info, float(state.amount));
                    break;
                case SPELL_AURA_OBS_MOD_HEALTH:
                    Heal(caster, self, aura->info, self->healthMost * state.amount * 0.01f);
                    break;
                case SPELL_AURA_PERIODIC_ENERGIZE: {
                    const int32 power = std::clamp(effect.MiscValue, 0, int32(MAX_POWERS) - 1);
                    self->power[power] = std::min(self->powerMost[power], self->power[power] + state.amount);
                    break;
                }
                case SPELL_AURA_PERIODIC_MANA_LEECH: {
                    const int32 drained = std::min(self->power[POWER_MANA], state.amount);
                    self->power[POWER_MANA] -= drained;
                    caster->power[POWER_MANA] = std::min(caster->powerMost[POWER_MANA], caster->power[POWER_MANA] + (aura->info->IsChanneled() ? drained : 0));
                    break;
                }
                case SPELL_AURA_PERIODIC_TRIGGER_SPELL: {
                    SpellInfo const* bolt = sSpellMgr->GetSpellInfo(effect.TriggerSpell);
                    Unit* at = self;

                    if (aura->info->IsChanneled() && self == caster) {
                        Unit* aimed = UnitOf(self->spells[CURRENT_CHANNELED_SPELL].m_targets.unit);
                        at = aimed ? aimed : self;
                    }

                    if (bolt && bolt->Speed > 0.0f && at != caster) {
                        const float seconds = caster->GetExactDist(at) / bolt->Speed;
                        Tell(PlayerbotFight::KIND_THROW, caster, at, bolt->Id, 0.0f, seconds);
                        s_missiles.push_back({bolt->Id, SlotOf(caster), SlotOf(at), s_now + uint32(seconds * 1000.0f), 0, false});
                    } else {
                        Trigger(caster, effect.TriggerSpell, at);
                    }
                    break;
                }
                default:
                    break;
            }
        }

        if (!aura->ended && aura->duration > 0) {
            aura->duration = std::max(0, aura->duration - int32(SLICE));

            if (!aura->duration) {
                EndAura(aura);
                ended = true;
            }
        }
    }

    if (ended) {
        Refresh(self);
    }
}

// Auras that are over go only when nobody can hold on to them any more.
void Sweep(Player* self) {
    if (std::none_of(self->auras.begin(), self->auras.end(), [](auto const& a) { return a->ended; })) {
        return;
    }

    self->auras.erase(std::remove_if(self->auras.begin(), self->auras.end(), [](auto const& a) { return a->ended; }), self->auras.end());
    Refresh(self);
}

void TickPower(Player* self) {
    Fighter& mine = Of(self);
    const float seconds = SLICE * 0.001f;
    float gain = 0.0f;
    const Powers type = self->GetPowerType();

    if (type == POWER_ENERGY) {
        gain = 10.0f * seconds * self->ShareOf(SPELL_AURA_MOD_POWER_REGEN_PERCENT);
    } else if (type == POWER_RAGE) {
        gain = self->IsInCombat() ? 0.0f : -10.0f * seconds;
    } else {
        gain = mine.baseMana * seconds * (s_now > mine.lastCost + 5000 ? 0.012f : 0.004f) * self->ShareOf(SPELL_AURA_MOD_POWER_REGEN_PERCENT);
    }

    mine.carry += gain;
    const int32 whole = int32(mine.carry);
    mine.carry -= whole;
    self->power[type] = std::clamp(self->power[type] + whole, 0, self->powerMost[type]);

    if (s_endless) {
        self->power[POWER_MANA] = self->powerMost[POWER_MANA];
    }

    if (!self->IsInCombat() && !self->combat.refs.empty()) {
        for (auto& ref : self->combat.refs) {
            delete ref.second;
        }

        self->combat.refs.clear();
    }
}

void TickCasts(Player* self) {
    if (Spell* cast = self->GetCurrentSpell(CURRENT_GENERIC_SPELL)) {
        Unit* target = UnitOf(cast->m_targets.unit);
        SpellInfo const* spell = cast->m_spellInfo;

        if ((self->walks && (spell->InterruptFlags & 1)) || (!cast->m_targets.unit.IsEmpty() && (!target || !target->IsAlive()))) {
            StopCast(self, CURRENT_GENERIC_SPELL, false);
        } else if ((cast->left -= SLICE) <= 0) {
            cast->state = SPELL_STATE_FINISHED;
            const bool other = target && target != self;

            if (other && (!self->IsWithinLOSInMap(target) || self->GetExactDist(target) > spell->GetMaxRange(target->team == self->team) + 8.0f || (target->team != self->team && self->GetExactDist(target) < Nearest(self, target, spell)) || (target->team != self->team && target->HasStealthAura()))) {
                Tell(PlayerbotFight::KIND_STOP, self, nullptr, spell->Id);
            } else {
                Go(self, spell, target);
            }
        }
    }

    if (Spell* cast = self->GetCurrentSpell(CURRENT_CHANNELED_SPELL)) {
        Unit* target = UnitOf(cast->m_targets.unit);
        cast->left -= SLICE;

        if (cast->left <= 0) {
            StopCast(self, CURRENT_CHANNELED_SPELL, true);
        } else if ((self->walks && !cast->m_spellInfo->IsMoveAllowedChannel()) || (!cast->m_targets.unit.IsEmpty() && (!target || !target->IsAlive()))) {
            StopCast(self, CURRENT_CHANNELED_SPELL, false);
        }
    }
}

void TickSwings(Player* self) {
    Fighter& mine = Of(self);
    const float seconds = SLICE * 0.001f;

    for (float& left : mine.swing) {
        left = std::max(0.0f, left - seconds);
    }

    mine.shot = std::max(0.0f, mine.shot - seconds);

    // Half a second of every shot is aiming, and that one does standing still (Unit::_UpdateAutoRepeatSpell).
    if (self->walks && mine.shotKind != PlayerbotFight::SHOT_NONE) {
        mine.shot = std::max(mine.shot, 0.5f * PaceOf(self, 2) / std::max(0.1f, mine.pace[2]));
    }

    const bool able = !mine.busy && !self->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING) && !self->HasUnitFlag(UNIT_FLAG_PACIFIED);
    Unit* victim = self->GetVictim();

    if (able && victim && self->IsValidAttackTarget(victim) && !self->HasStealthAura() && !self->IsNonMeleeSpellCast(false, false, true) && self->IsWithinMeleeRange(victim) && self->HasInArc(2.0f * float(M_PI) / 3.0f, victim)
        && !victim->HasBreakableByDamageCrowdControlAura() && self->IsWithinLOSInMap(victim)) {
        const bool pair = mine.weapon[1] > 0.0f && !self->shapeForm;

        for (int32 hand = 0; hand < (pair || (mine.weapon[1] > 0.0f && self->GetClass() != CLASS_DRUID) ? 2 : 1); hand++) {
            if (mine.swing[hand] > 0.0f || !victim->IsAlive()) {
                continue;
            }

            mine.swing[hand] = PaceOf(self, hand);

            // One hand after the other, not both at once.
            if (!hand && mine.weapon[1] > 0.0f && mine.swing[1] < 0.3f) {
                mine.swing[1] = 0.4f;
            }

            Spell* next = hand ? nullptr : self->GetCurrentSpell(CURRENT_MELEE_SPELL);
            EndByFlag(self, AURA_INTERRUPT_FLAG_MELEE_ATTACK);

            if (next && self->GetPower(next->m_spellInfo->PowerType) >= next->m_spellInfo->CalcPowerCost(self, SPELL_SCHOOL_MASK_NORMAL)) {
                next->state = SPELL_STATE_FINISHED;
                Go(self, next->m_spellInfo, victim);
            } else {
                if (next) {
                    next->state = SPELL_STATE_FINISHED;
                }

                Tell(PlayerbotFight::KIND_SWING, self, victim, 0, float(hand));
                Strike(self, victim, nullptr, Blow(self, hand), hand);
            }
        }
    }

    // A hunter's bow goes on by itself: on the realm the bots' own driver sees to that.
    if (Unit* prey = UnitOf(self->target); prey && mine.shotKind == PlayerbotFight::SHOT_BOW && able && !self->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && self->IsValidAttackTarget(prey)) {
        SpellInfo const* shot = sSpellMgr->GetSpellInfo(kHunterAutoShotSpellId);

        if (shot && self->GetExactDist(prey) >= Nearest(self, prey, shot)) {
            Cast(self, shot, prey);
        }
    }

    Spell* repeat = self->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL);

    if (!repeat) {
        return;
    }

    Unit* target = UnitOf(repeat->m_targets.unit);

    if (!target || !target->IsAlive() || !self->IsValidAttackTarget(target)) {
        StopCast(self, CURRENT_AUTOREPEAT_SPELL, false);
        return;
    }

    const float way = self->GetExactDist(target);
    SpellInfo const* spell = repeat->m_spellInfo;

    if (able && !self->walks && mine.shot <= 0.0f && mine.shotKind != PlayerbotFight::SHOT_NONE && !self->IsNonMeleeSpellCast(false, false, true) && way >= Nearest(self, target, spell) && way <= spell->GetMaxRange() + 3.0f
        && self->IsWithinLOSInMap(target) && self->HasInArc(float(M_PI), target) && !target->HasBreakableByDamageCrowdControlAura()) {
        const float flight = way / (spell->Speed > 0.0f ? spell->Speed : 40.0f);
        mine.shot = mine.shotKind == PlayerbotFight::SHOT_WAND ? 1.6f : PaceOf(self, 2);
        Tell(PlayerbotFight::KIND_SHOOT, self, target, spell->Id, 0.0f, flight);
        s_missiles.push_back({spell->Id, SlotOf(self), SlotOf(target), s_now + uint32(flight * 1000.0f), 0, true});
        Engage(self, target);
    }
}

void TickMissiles() {
    std::vector<Missile> landed;

    for (size_t i = 0; i < s_missiles.size();) {
        if (s_missiles[i].lands <= s_now) {
            landed.push_back(s_missiles[i]);
            s_missiles.erase(s_missiles.begin() + i);
        } else {
            i++;
        }
    }

    for (Missile const& missile : landed) {
        Player* from = At(missile.from);
        Player* to = At(missile.to);
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(missile.spell);

        if (!from || !to || !spell || !to->IsAlive()) {
            continue;
        }

        if (missile.shot) {
            Strike(from, to, spell, Of(from).shotKind == PlayerbotFight::SHOT_WAND ? frand(120.0f, 180.0f) : Blow(from, 2), 2);
        } else {
            Tell(PlayerbotFight::KIND_LAND, to, from, missile.spell);
            Hit(from, spell, to, missile.combo, false);
        }
    }
}

void TickGrounds() {
    for (size_t i = 0; i < s_grounds.size();) {
        Ground ground = s_grounds[i];
        Player* from = At(ground.from);
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(ground.spell);

        if (!from || !spell || ground.until <= s_now) {
            s_grounds.erase(s_grounds.begin() + i);
            continue;
        }

        if (ground.next > s_now) {
            i++;
            continue;
        }

        s_grounds[i].next = s_now + (ground.trap ? 200 : 1000);
        const Position at(ground.at[0], ground.at[1], ground.at[2]);
        std::vector<Unit*> near;

        if (ground.trap) {
            Near(near, from, at, 2.5f, true);

            if (!near.empty()) {
                s_grounds.erase(s_grounds.begin() + i);

                if (spell->Name == "Freezing Trap") {
                    Trigger(from, 14309, near.front());
                } else if (spell->Name == "Frost Trap") {
                    // One field of ice for all of them.
                    Trigger(from, 13810, near.front());
                } else if (spell->Name == "Immolation Trap") {
                    Trigger(from, 14301, near.front());
                } else {
                    Tell(PlayerbotFight::KIND_LAND, near.front(), from, 14317);

                    for (Unit* unit : near) {
                        Hurt(from, unit, spell, 230.0f, SPELL_SCHOOL_MASK_FIRE, true);
                    }
                }

                continue;
            }

            i++;
            continue;
        }

        // Once a second what the effects say of a tick, or of the spell that a tick casts.
        for (SpellEffectInfo const& effect : spell->_effects) {
            if (effect.Effect != SPELL_EFFECT_PERSISTENT_AREA_AURA) {
                continue;
            }

            SpellInfo const* tick = effect.TriggerSpell ? sSpellMgr->GetSpellInfo(effect.TriggerSpell) : nullptr;
            float amount = effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE ? float(effect.CalcValue(from)) / std::max(1.0f, effect.Amplitude * 0.001f) : 0.0f;
            amount = tick && tick->_effects[0].Effect == SPELL_EFFECT_SCHOOL_DAMAGE ? float(tick->_effects[0].CalcValue(from)) : amount;
            near.clear();
            Near(near, from, at, effect.Radius > 0.0f ? effect.Radius : 8.0f, true);

            for (Unit* unit : near) {
                if (amount > 0.0f) {
                    Hurt(from, unit, spell, amount + HealFactor(from, spell, 0.04f, false), spell->SchoolMask, false);
                }

                if (effect.ApplyAuraName == SPELL_AURA_MOD_DECREASE_SPEED && unit->IsAlive()) {
                    // It lasts for as long as one stands in it, and is a new one only for who has just come in.
                    auto in = [&]() {
                        auto there = std::find_if(unit->auras.begin(), unit->auras.end(), [&](std::unique_ptr<Aura> const& a) { return !a->ended && a->info == spell && a->caster == from->GetGUID(); });
                        return there != unit->auras.end() ? there->get() : nullptr;
                    };

                    if (!in()) {
                        AddAura(from, spell, 1u << effect.EffectIndex, unit, 0, true);
                    }

                    if (Aura* aura = in()) {
                        aura->duration = 1500;
                    }
                }
            }
        }

        i++;
    }
}

// --- what they do about it ---

void Wish(Player* self, PlayerbotFight::Wish wish, Unit const* who, float range, uint32 time) {
    Of(self).order = {wish, SlotOf(who), range};
    Of(self).orderUntil = s_now + time;
}

Unit* Closest(Player* self) {
    Unit* best = nullptr;
    float least = 0.0f;

    for (auto const& other : s_players) {
        if (other && self->IsValidAttackTarget(other.get()) && !other->HasBreakableByDamageCrowdControlAura()) {
            const float way = self->GetExactDist(other.get()) + (self->IsWithinLOSInMap(other.get()) ? 0.0f : 25.0f) + other->GetHealthPct() * 0.05f;

            if (!best || way < least) {
                best = other.get();
                least = way;
            }
        }
    }

    return best;
}

// Where a hunter stands, which on the realm is not for its spells to say either (DriveHunterKiteLoop): as far off as it
// shoots, still for the half second of every Auto Shot and on the move in between, and away from who comes too near. One
// that has learned Mongoose Bite keeps nearer and goes up to who is stung for it.
bool DriveHunter(Player* self) {
    Fighter& mine = Of(self);
    Unit* prey = UnitOf(self->target);
    prey = prey && self->IsValidAttackTarget(prey) ? prey : self->GetVictim();
    playerbot::HunterAutoShotRangeInfo range;

    if (!prey || !self->IsValidAttackTarget(prey) || !playerbot::PvpCore::GetHunterAutoShotRange(self, prey, range)) {
        mine.planted = 0;
        return false;
    }

    // What needs it to stand still, or has it in the air, comes first.
    if (mine.turn.spell || mine.pending.spell || self->IsNonMeleeSpellCast(false, false, true)) {
        return true;
    }

    const float way = range.exactDistance;
    const float most = range.maxRange - range.movingAllowance;
    const float least = range.minRange + playerbot::PLAYERBOT_HUNTER_AUTOSHOT_MIN_SAFETY_MARGIN;
    const bool bites = self->HasSpell(MONGOOSE_BITE);
    const float ideal = bites ? std::max(10.0f, least + 1.0f) : std::max(least + 1.0f, most - 5.0f);
    const bool goesIn = bites && !self->history.HasCooldown(MONGOOSE_BITE) && std::any_of(prey->auras.begin(), prey->auras.end(), [&](std::unique_ptr<Aura> const& aura) {
        const uint32 first = aura->info->GetFirstRankSpell()->Id;
        return !aura->ended && aura->caster == self->GetGUID() && (first == 1978 || first == 3034 || first == 3043);
    });
    const float wanted = goesIn ? 3.0f : ideal;
    const bool sees = self->IsWithinLOSInMap(prey);
    const float haste = PaceOf(self, 2) / std::max(0.1f, mine.pace[2]);
    const float speed = prey->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED) || !prey->walks ? 0.0f : RUNS * SpeedOf(prey);
    const float leaves = std::max(0.0f, speed * std::cos(prey->m_orientation - self->GetAbsoluteAngle(prey)));
    const bool escapes = leaves > 0.0f && way + leaves * (0.5f * haste + 0.1f) > most;
    const bool tooNear = way <= least;

    auto stand = [&]() {
        Wish(self, PlayerbotFight::WISH_STAND, nullptr, 0.0f, 3 * DRIVE);
        AimAt(self, prey, 3 * DRIVE);
        mine.fled = 0;
        return true;
    };

    auto flee = [&](float to) {
        // There is nowhere to.
        if (mine.cornered > s_now) {
            return false;
        }

        if (!mine.fled || self->walks) {
            mine.fled = s_now;
        } else if (s_now - mine.fled > 600) {
            mine.fled = 0;
            mine.cornered = s_now + 1500;
            return false;
        }

        Wish(self, PlayerbotFight::WISH_FLEE, prey, to - 2.0f, 3 * DRIVE);
        return true;
    };

    auto keep = [&]() {
        // After somebody on the run it runs until well inside, in one go.
        if (!goesIn && leaves > 2.0f) {
            if (escapes || way > (self->walks ? std::max(least + 3.0f, ideal - 10.0f) : ideal + 2.0f)) {
                Wish(self, PlayerbotFight::WISH_REACH, prey, std::max(least + 1.0f, ideal - 15.0f), 3 * DRIVE);
                mine.fled = 0;
                return true;
            }

            return stand();
        }

        if (std::fabs(way - wanted) <= 2.0f) {
            return stand();
        }

        if (way > wanted) {
            Wish(self, PlayerbotFight::WISH_REACH, prey, wanted, 3 * DRIVE);
            mine.fled = 0;
            return true;
        }

        return goesIn || flee(wanted) ? true : stand();
    };

    if (playerbot::PvpCore::HasBreakableCrowdControlFor(self, prey)) {
        mine.planted = 0;
        StopCast(self, CURRENT_AUTOREPEAT_SPELL, false);
        return way < least + 6.0f && flee(std::max(least + 8.0f, 17.0f)) ? true : stand();
    }

    if (goesIn && self->IsWithinMeleeRange(prey)) {
        mine.planted = 0;
        self->victim = prey->GetGUID();
        stand();
        Cast(self, sSpellMgr->GetSpellInfo(MONGOOSE_BITE), prey);
        return true;
    }

    if (!sees) {
        mine.planted = 0;
        Wish(self, PlayerbotFight::WISH_REACH, prey, std::max(2.0f, self->GetDistance(prey) - 6.0f), 5 * DRIVE);
        return true;
    }

    if (tooNear && !goesIn) {
        mine.planted = 0;
        return flee(std::max(least + 6.0f, 15.0f)) ? true : stand();
    }

    mine.planted = goesIn || mine.planted <= s_now ? 0 : mine.planted;

    if (mine.planted) {
        if (mine.shot <= PLANT_LEAD) {
            return stand();
        }

        // It has shot.
        mine.planted = 0;
        return keep();
    }

    // No stopping in front of somebody who gets here before the next shot has left.
    if (!goesIn && speed > 0.0f && prey->HasInArc(float(M_PI) / 2.0f, self)) {
        const uint8 kind = prey->GetClass();
        Item const* arms = prey->ToPlayer() ? prey->ToPlayer()->GetWeaponForAttack(BASE_ATTACK, true) : nullptr;
        const bool fists = kind == CLASS_WARRIOR || kind == CLASS_ROGUE || ((kind == CLASS_SHAMAN || kind == CLASS_PALADIN) && arms && arms->GetTemplate()->InventoryType == INVTYPE_2HWEAPON);
        const float time = std::max(0.5f * haste, prey->victim == self->GetGUID() ? mine.shot : 0.0f) + 0.1f;

        if (fists && way - speed * time <= least && flee(std::max(least + 6.0f, 15.0f))) {
            return true;
        }
    }

    if (!goesIn && way <= most && !escapes && mine.shot <= PLANT_LEAD) {
        mine.planted = s_now + PLANT_MOST;
        return stand();
    }

    return keep();
}

void Think(Player* self) {
    Fighter& mine = Of(self);
    mine.think = s_now + THINK + urand(0, 60);

    if (mine.busy || mine.pending.spell || (mine.turn.spell && !mine.turn.cast)) {
        return;
    }

    playerbot::PvpValues values = playerbot::PvpCore::CollectValues(self);
    values.battlegroundState = playerbot::BattlegroundState::Active;
    values.inBattleground = true;
    PvpClassSpellContext context = playerbot::PvpCore::BuildClassSpellContext(self, values);
    mine.thought = std::string(context.actionName ? context.actionName : "nothing") + " (" + (context.reason ? context.reason : "") + ") spell " + std::to_string(context.spellId) + " move " + std::to_string(int32(context.movementDirective));
    Unit* moveTo = UnitOf(context.movementTargetGuid);

    if (!moveTo) {
        moveTo = self->GetVictim() ? self->GetVictim() : UnitOf(self->target);
    }

    const bool intends = context.spellId != 0;
    bool moves = false;
    const PlayerbotFight::Order before = mine.order;
    const uint32 beforeUntil = mine.orderUntil;

    switch (context.movementDirective) {
        case Directive::ReachMeleeRange:
            if (moveTo) {
                Wish(self, PlayerbotFight::WISH_REACH, moveTo, 2.5f, 1200);
                moves = true;

                if (moveTo->team != self->team) {
                    self->target = self->victim = moveTo->GetGUID();
                }
            }
            break;
        case Directive::ReachSpellRange:
            if (moveTo) {
                const float way = self->GetDistance(moveTo);
                float range = std::max(1.0f, context.movementFollowRange > 0.0f ? context.movementFollowRange : 29.0f);
                range = range >= way ? std::max(1.0f, way - 2.0f) : range;
                Wish(self, PlayerbotFight::WISH_REACH, moveTo, range, 1200);
                moves = true;

                if (moveTo->team != self->team) {
                    self->target = moveTo->GetGUID();
                }
            }
            break;
        case Directive::FleeTooCloseForSpell:
            if (moveTo) {
                Wish(self, PlayerbotFight::WISH_FLEE, moveTo, context.movementFollowRange > 0.0f ? context.movementFollowRange : 15.0f, 1500);
                moves = true;
            }
            break;
        case Directive::DropInvalidTarget:
            self->target.Clear();
            self->victim.Clear();
            break;
        case Directive::LeaveShapeshiftForm:
            EndAuras(self, [](Aura* a) { return a->info->HasAura(SPELL_AURA_MOD_SHAPESHIFT); });
            Refresh(self);
            break;
        case Directive::ResetCombatState:
            self->target.Clear();
            self->victim.Clear();
            StopCasts(self);
            break;
        default:
            break;
    }

    bool acted = moves;

    if (intends && context.shouldExecute && context.targetMode != TargetMode::Pet) {
        uint32 id = ResolveKnownPlayerSpellInChain(self, context.spellId);
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(id);
        Unit* target = context.targetMode == TargetMode::Self ? static_cast<Unit*>(self) : UnitOf(context.targetGuid);

        if (context.targetMode == TargetMode::Ally && !context.allyTargetGuid.IsEmpty() && !target) {
            target = UnitOf(context.allyTargetGuid);
        }

        if (spell && (target || context.targetMode == TargetMode::Self)) {
            char const* why = Cast(self, spell, target, &context);
            mine.thought += why ? std::string(" refused: ") + why : std::string(" done");
            acted = acted || !why;
            self->status = !why ? "cast_executed spell=" + std::to_string(context.spellId) : !strcmp(why, "sight") ? "cast_failed_no_los" : std::string("cast_failed_") + why;

            if (why && target && target != self && !moves) {
                if (!strcmp(why, "range") || !strcmp(why, "sight")) {
                    const float most = spell->GetMaxRange(target->team == self->team);
                    Wish(self, PlayerbotFight::WISH_REACH, target, !strcmp(why, "sight") ? std::max(2.0f, self->GetDistance(target) - 6.0f) : most <= 5.5f ? 2.5f : most - 3.0f, 1000);
                    acted = true;
                } else if (!strcmp(why, "front")) {
                    Wish(self, PlayerbotFight::WISH_BEHIND, target, 2.5f, 800);
                    acted = true;
                }
            }
        }
    } else if (intends && context.targetMode == TargetMode::Pet) {
        if (SpellInfo const* spell = sSpellMgr->GetSpellInfo(context.spellId)) {
            self->history.until[spell->Id] = s_now + std::max(10000u, spell->GetRecoveryTime());
        }
    }

    // On the realm the battleground's own orders send a bot that has nothing to do to the next place. Here there is only
    // the enemy.
    if (!acted && !self->IsNonMeleeSpellCast(false, false, true) && mine.orderUntil <= s_now) {
        Unit* enemy = self->GetVictim() ? self->GetVictim() : UnitOf(self->target);
        enemy = enemy && self->IsValidAttackTarget(enemy) ? enemy : Closest(self);

        if (enemy) {
            const bool fists = mine.shotKind == PlayerbotFight::SHOT_NONE && self->GetPowerType() != POWER_MANA;
            const float range = fists || self->shapeForm == FORM_CAT || self->shapeForm == FORM_BEAR || self->shapeForm == FORM_DIREBEAR || self->GetClass() == CLASS_PALADIN || (self->GetClass() == CLASS_SHAMAN && mine.tree == 1) ? 2.5f : 26.0f;
            self->target = enemy->GetGUID();

            if (range < 5.0f) {
                self->victim = enemy->GetGUID();
            }

            if (self->GetExactDist(enemy) > range + 2.0f || !self->IsWithinLOSInMap(enemy)) {
                Wish(self, PlayerbotFight::WISH_REACH, enemy, self->IsWithinLOSInMap(enemy) ? range : 5.0f, 1000);
            }
        }
    }

    // A hunter goes where DriveHunter has it go.
    if (mine.driven > s_now) {
        mine.order = before;
        mine.orderUntil = beforeUntil;
    }
}

void Slice() {
    s_now += SLICE;

    for (int32 i = 0; i < PlayerbotFight::MOST; i++) {
        Player* self = At(i);

        if (!self || !self->IsAlive()) {
            continue;
        }

        TickPower(self);
        TickAuras(self);

        if (!self->IsAlive()) {
            continue;
        }

        if (self->walks) {
            EndByFlag(self, AURA_INTERRUPT_FLAG_MOVE);
        }

        TickCasts(self);

        if (self->IsAlive()) {
            TickSwings(self);
        }

        if (self->IsAlive()) {
            TickTotems(self);
        }

        if (self->IsAlive()) {
            TickTurn(self);
            TickPending(self);
        }

        if (self->IsAlive() && self->GetClass() == CLASS_HUNTER && s_fighters[i].drive <= s_now && !s_fighters[i].busy && !self->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING)) {
            s_fighters[i].drive = s_now + DRIVE;
            s_fighters[i].driven = DriveHunter(self) ? s_now + 3 * DRIVE : 0;
        }

        if (self->IsAlive() && s_fighters[i].think <= s_now) {
            Think(self);
        }
    }

    TickMissiles();
    TickGrounds();

    for (auto const& player : s_players) {
        if (player) {
            Sweep(player.get());
        }
    }
}

void Roster() {
    s_map.players.all.clear();

    for (Group& group : s_groups) {
        group.members.clear();
    }

    for (auto const& player : s_players) {
        if (player) {
            s_map.players.all.push_back({player.get()});
            s_groups[player->team ? 1 : 0].members.push_back({player.get()});
        }
    }

    for (Group& group : s_groups) {
        for (size_t i = 0; i + 1 < group.members.size(); i++) {
            group.members[i].after = &group.members[i + 1];
        }
    }
}

void Forget() {
    for (auto& player : s_players) {
        player.reset();
    }

    for (Fighter& fighter : s_fighters) {
        fighter = Fighter();
    }

    s_events.clear();
    s_missiles.clear();
    s_grounds.clear();
    s_pets.clear();
    s_pets.resize(PlayerbotFight::MOST);
    Roster();
}

}

Creature* ObjectAccessor::GetCreature(WorldObject const&, ObjectGuid const& guid) {
    const uint64 value = guid.GetRawValue();

    if (value < 3000 || value >= 3000 + uint64(PlayerbotFight::MOST * MAX_SUMMON_SLOT)) {
        return nullptr;
    }

    return s_fighters[(value - 3000) / MAX_SUMMON_SLOT].totems[(value - 3000) % MAX_SUMMON_SLOT].get();
}

namespace playerbot::JumpTurn {

// A cone is a quarter of a circle; a little less for who is on the move.
float FacingArc(SpellInfo const* spell) { return spell && ConeReach(spell) > 0.0f ? 80.0f * float(M_PI) / 180.0f : float(M_PI); }
bool IsActive(Player const* player) { return player && Of(player).turn.spell; }
bool IsCastPending(Player const* player) { return IsActive(player) && !Of(player).turn.cast; }
bool IsSeenInFront(Player const* player, Unit const* target, SpellInfo const* spell) { return player->HasInArc(FacingArc(spell), target); }
bool HasRoom(Player const* player, Unit const* target, PvpClassSpellContext const& context, SpellInfo const* spell) { return CheckJump(player, target, &context, spell) == Outcome::Started; }

bool MustWaitToTurn(Player const* player, Unit const* target, PvpClassSpellContext const& context, SpellInfo const* spell) {
    return player->walks && !IsSeenInFront(player, target, spell) && CheckJump(player, target, &context, spell) == Outcome::NoRoom;
}

}

namespace DispelMemory {

Ledger s_ledger;

void Note(Unit const* recipient, ObjectGuid caster, uint32 spell) {
    if (recipient && SlotOf(recipient) >= 0) {
        s_ledger.Note(recipient->GetGUID().GetRawValue(), caster.GetRawValue(), spell, s_now);
    }
}

std::vector<Removal> Recent(Unit const* recipient, Milliseconds window) {
    return recipient ? s_ledger.Recent(recipient->GetGUID().GetRawValue(), uint64(window.count()), s_now) : std::vector<Removal>();
}

}

namespace Bridge {

void Begin(PlayerbotData::Source* source, uint32_t seed, bool endless) {
    s_source = source;
    s_endless = endless;
    s_dice = seed ? seed : 1;
    Forget();

    if (s_chainOf.empty()) {
        LearnRanks();

        for (size_t i = 0; WRAPPED[i]; i += 2) {
            s_wrapped[WRAPPED[i]] = WRAPPED[i + 1];
        }

        std::vector<PlayerbotData::Talent> talents;
        source->GetTalents(talents);

        for (PlayerbotData::Talent const& talent : talents) {
            s_talents.emplace_back(new TalentEntry);
            s_talents.back()->ID = talent.id;
            s_talents.back()->TabID = talent.tab;

            for (int i = 0; i < 5; i++) {
                s_talents.back()->SpellRank[i] = talent.ranks[i];

                if (talent.ranks[i]) {
                    s_talentRanks.insert(uint32(talent.ranks[i]));
                }
            }

            sTalentStore.push_back(s_talents.back().get());
        }

        playerbot::PvpCore::LoadConfig();
    }
}

void End() {
    Forget();
    s_source = nullptr;
}

// The tree the bots see in some talents, -1 for none.
int32 TreeOfTalents(int32 classID, std::unordered_set<uint32> const& talents) {
    if (talents.empty()) {
        return -1;
    }

    std::unique_ptr<Player> probe(new Player);
    probe->classID = uint8(classID);
    probe->talents = talents;
    return int32(DetectClassicClassProfile(probe.get()).profile) - int32(ClassicClassProfile::PrimaryClassic);
}

// What somebody with these talents knows, when a bot of the same tree knows these spells: the ranks a trainer teaches of
// its own talents, and none of a talent that it lacks (export_builds.py does the same for the bots).
void Learn(Player& self, int const* spells, int count) {
    for (int i = 0; i < count; i++) {
        auto chain = s_chainOf.find(spells[i]);
        const bool lacks = chain != s_chainOf.end() && s_talentRanks.count(chain->second->front())
            && std::none_of(chain->second->begin(), chain->second->end(), [&](uint32 rank) { return self.talents.count(rank) != 0; });

        if (!lacks) {
            self.known[spells[i]] = PlayerSpell();
        }
    }

    for (uint32 talent : self.talents) {
        self.known[talent] = PlayerSpell();
        auto chain = s_chainOf.find(talent);

        for (uint32 rank : chain != s_chainOf.end() ? *chain->second : std::vector<uint32>()) {
            SpellInfo const* spell = s_talentRanks.count(rank) ? nullptr : sSpellMgr->GetSpellInfo(rank);

            if (spell && spell->SpellLevel <= 60) {
                self.known[rank] = PlayerSpell();
            }
        }
    }
}

void Join(int32_t slot, int32_t team, int32_t classID, int32_t raceID, int32_t tree, PlayerbotFight::Arms arms, PlayerbotFight::Shot shot, float radius, const std::vector<int32_t>& talents, PlayerbotFight::Blade blade) {
    if (slot < 0 || slot >= PlayerbotFight::MOST) {
        return;
    }

    const std::unordered_set<uint32> own(talents.begin(), talents.end());
    const int32 ownTree = TreeOfTalents(classID, own);
    tree = ownTree >= 0 ? ownTree : tree;

    std::vector<int const*> builds;

    for (int const* at = BUILDS; at[0]; at += 4 + at[2] + at[3]) {
        if (at[0] == classID && (tree < 0 || at[1] == tree)) {
            builds.push_back(at);
        }
    }

    if (builds.empty()) {
        return;
    }

    PlayerbotFight::Leave(slot);
    int const* build = builds[urand(0, uint32(builds.size() - 1))];
    s_players[slot].reset(new Player);
    Player& self = *s_players[slot];
    Fighter& mine = s_fighters[slot];
    self.m_guid = ObjectGuid(uint64(slot + 1));
    self.team = team;
    self.classID = uint8(classID);
    self.raceID = uint8(raceID);
    self.reach = std::max(1.0f, radius);
    mine.tree = build[1];
    mine.shotKind = shot;

    if (ownTree >= 0) {
        self.talents = own;
        Learn(self, build + 4 + build[2], build[3]);
    } else {
        for (int i = 0; i < build[2] + build[3]; i++) {
            self.known[build[4 + i]] = PlayerSpell();

            if (i < build[2]) {
                self.talents.insert(build[4 + i]);
            }
        }
    }

    for (auto const& known : self.known) {
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(known.first);

        if (!spell || !spell->IsPassive()) {
            continue;
        }

        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; i++) {
            SpellEffectInfo const& effect = spell->_effects[i];

            if (effect.IsAura(SPELL_AURA_ADD_FLAT_MODIFIER) || effect.IsAura(SPELL_AURA_ADD_PCT_MODIFIER)) {
                self.talentMods.push_back({spell, i, effect.MiscValue, effect.ApplyAuraName == SPELL_AURA_ADD_PCT_MODIFIER, float(effect.CalcValue(&self))});
            }
        }
    }

    // Health, armor and what they hit with, as in the gear of a level 60 battleground.
    struct Body { int32 health, mana, armor; float attack, spell, heal; };
    static Body const bodies[12] = {{}, {4900, 0, 4600, 1050, 0, 0}, {4500, 4100, 4500, 700, 160, 450}, {4000, 3800, 2900, 1050, 0, 0}, {3900, 0, 2000, 1000, 0, 0}, {3700, 5600, 1150, 100, 320, 560}, {}, {4300, 4500, 2900, 650, 300, 500}, {3700, 5300, 1100, 100, 380, 0}, {4700, 4900, 1150, 100, 380, 0}, {}, {4200, 4600, 2100, 850, 300, 540}};
    Body const& body = bodies[classID];
    mine.baseHealth = self.health = self.healthMost = body.health;
    mine.baseMana = body.mana;
    mine.armor = body.armor + (arms == PlayerbotFight::ARMS_SHIELD ? 2300 : 0);
    mine.attackPower = body.attack;
    mine.spellPower = body.spell;
    mine.healPower = body.heal;
    self.power[POWER_MANA] = self.powerMost[POWER_MANA] = body.mana;
    self.power[POWER_ENERGY] = self.powerMost[POWER_ENERGY] = 100;
    self.powerMost[POWER_RAGE] = 1000;

    const bool pair = arms == PlayerbotFight::ARMS_PAIR;
    const bool dagger = blade == PlayerbotFight::BLADE_GUESS ? classID == CLASS_ROGUE && mine.tree != 1 : blade == PlayerbotFight::BLADE_DAGGER;
    auto hold = [&](int32 hand, uint32 kind, uint32 type, uint32 place, float damage, float pace) {
        self.holds[hand] = true;
        self.hands[hand].proto.ItemId = 1 + hand;
        self.hands[hand].proto.Class = kind;
        self.hands[hand].proto.SubClass = type;
        self.hands[hand].proto.InventoryType = place;
        mine.weapon[hand] = damage;
        mine.pace[hand] = pace;
    };

    switch (arms) {
        case PlayerbotFight::ARMS_TWO:
            hold(0, ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_SWORD2, INVTYPE_2HWEAPON, 210.0f, 3.4f);
            break;
        case PlayerbotFight::ARMS_STAFF:
            hold(0, ITEM_CLASS_WEAPON, ITEM_SUBCLASS_WEAPON_STAFF, INVTYPE_2HWEAPON, 150.0f, 3.2f);
            break;
        case PlayerbotFight::ARMS_NONE:
            mine.weapon[0] = 20.0f;
            break;
        default:
            hold(0, ITEM_CLASS_WEAPON, dagger ? ITEM_SUBCLASS_WEAPON_DAGGER : ITEM_SUBCLASS_WEAPON_SWORD, INVTYPE_WEAPONMAINHAND, dagger ? 80.0f : 115.0f, dagger ? 1.8f : 2.6f);
            break;
    }

    if (pair) {
        hold(1, ITEM_CLASS_WEAPON, dagger ? ITEM_SUBCLASS_WEAPON_DAGGER : ITEM_SUBCLASS_WEAPON_SWORD, INVTYPE_WEAPONOFFHAND, 75.0f, 1.8f);
    } else if (arms == PlayerbotFight::ARMS_SHIELD) {
        hold(1, ITEM_CLASS_ARMOR, ITEM_SUBCLASS_ARMOR_SHIELD, INVTYPE_SHIELD, 0.0f, 2.0f);
    }

    if (shot != PlayerbotFight::SHOT_NONE) {
        const bool wand = shot == PlayerbotFight::SHOT_WAND;
        hold(2, ITEM_CLASS_WEAPON, wand ? ITEM_SUBCLASS_WEAPON_WAND : ITEM_SUBCLASS_WEAPON_BOW, wand ? INVTYPE_RANGEDRIGHT : INVTYPE_RANGED, wand ? 140.0f : 125.0f, wand ? 1.6f : 2.8f);
    }

    if (classID == CLASS_HUNTER || classID == CLASS_WARLOCK) {
        s_pets[slot].reset(new Pet);
        self.pet = s_pets[slot].get();
        self.pet->m_guid = ObjectGuid(uint64(2000 + slot));
        self.pet->team = team;
        self.pet->health = self.pet->healthMost = 3000;
    }

    // Not all in the same moment.
    mine.think = s_now + urand(50, 400);
    Roster();
}

void Leave(int32_t slot) {
    Player* self = At(slot);

    if (!self) {
        return;
    }

    for (auto const& other : s_players) {
        if (!other || other.get() == self) {
            continue;
        }

        auto ref = other->combat.refs.find(self->GetGUID().GetRawValue());

        if (ref != other->combat.refs.end()) {
            delete ref->second;
            other->combat.refs.erase(ref);
        }

        other->victim = other->victim == self->GetGUID() ? ObjectGuid::Empty : other->victim;
        other->target = other->target == self->GetGUID() ? ObjectGuid::Empty : other->target;
        other->curses.erase(self->GetGUID().GetRawValue());

        if (other->comboTarget == self->GetGUID()) {
            other->comboTarget.Clear();
            other->combo = 0;
        }

        EndAuras(other.get(), [&](Aura* a) { return a->caster == self->GetGUID() && !a->info->IsPositive(); });
    }

    s_missiles.erase(std::remove_if(s_missiles.begin(), s_missiles.end(), [slot](Missile const& m) { return m.from == slot || m.to == slot; }), s_missiles.end());
    s_grounds.erase(std::remove_if(s_grounds.begin(), s_grounds.end(), [slot](Ground const& g) { return g.from == slot; }), s_grounds.end());
    s_players[slot].reset();
    s_pets[slot].reset();
    s_fighters[slot] = Fighter();
    Roster();
}

void Place(int32_t slot, float x, float y, float z, float facing, bool runs, float room) {
    if (Player* self = At(slot)) {
        self->m_positionX = x;
        self->m_positionY = y;
        self->m_positionZ = z;
        self->m_orientation = Position::NormalizeOrientation(facing);
        self->walks = runs;
        s_fighters[slot].room = runs ? room : 0.0f;

        if (self->pet) {
            static_cast<Position&>(*self->pet) = *self;
        }
    }
}

// What lasts and costs no time to think about: the server's bots do it while the gates are shut.
void Prepare() {
    static uint32 const lasting[] = {6673, 19740, 20217, 1459, 21562, 1243, 1126, 588, 7302, 6117, 168, 706, 687, 13165, 19506, 465, 7294, 324, 14752, 467};

    for (auto const& player : s_players) {
        if (!player) {
            continue;
        }

        for (uint32 first : lasting) {
            SpellInfo const* spell = sSpellMgr->GetSpellInfo(ResolveKnownPlayerSpellInChain(player.get(), first));

            if (!spell || !player->HasSpell(spell->Id)) {
                continue;
            }

            uint32 mask = 0;

            for (uint8 i = 0; i < MAX_SPELL_EFFECTS; i++) {
                mask |= spell->_effects[i].IsAura() ? 1u << i : 0;
            }

            const bool own = spell->GetSpellSpecific() != SPELL_SPECIFIC_NORMAL || first == 588;

            for (auto const& other : s_players) {
                if (other && !Of(other.get()).prepared && other->team == player->team && (!own || other == player || spell->GetSpellSpecific() == SPELL_SPECIFIC_AURA) && !other->HasAura(spell->Id)) {
                    AddAura(player.get(), spell, mask, other.get(), 0, true);
                }
            }
        }

        if (Of(player.get()).prepared) {
            continue;
        }

        if (player->GetClass() == CLASS_WARRIOR) {
            Trigger(player.get(), s_fighters[SlotOf(player.get())].tree == 2 ? 71 : 2457, player.get());
        }

        player->health = player->healthMost;
    }

    for (auto const& player : s_players) {
        if (player) {
            Of(player.get()).prepared = true;
        }
    }
}

void Occupy(int32_t slot, bool busy) {
    if (Player* self = At(slot)) {
        if (busy && !s_fighters[slot].busy) {
            StopCasts(self);
            StopCast(self, CURRENT_AUTOREPEAT_SPELL, false);
        }

        s_fighters[slot].busy = busy;
    }
}

uint32 s_left;

const std::vector<Event>& Step(uint32_t milliseconds) {
    s_events.clear();
    s_left = std::min<uint32>(s_left + milliseconds, 500);

    while (s_source && s_left >= SLICE) {
        s_left -= SLICE;
        Slice();
    }

    return s_events;
}

PlayerbotFight::Order Wants(int32_t slot) {
    Player* self = At(slot);

    if (!self || !self->IsAlive()) {
        return {PlayerbotFight::WISH_STAND, -1, 0.0f};
    }

    if (self->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_ROOT)) {
        return {PlayerbotFight::WISH_STAND, -1, 0.0f};
    }

    if (self->HasUnitState(UNIT_STATE_FLEEING | UNIT_STATE_CONFUSED)) {
        return {PlayerbotFight::WISH_STRAY, -1, 0.0f};
    }

    if (s_fighters[slot].pending.spell || self->GetCurrentSpell(CURRENT_GENERIC_SPELL) || (self->GetCurrentSpell(CURRENT_CHANNELED_SPELL) && !self->spells[CURRENT_CHANNELED_SPELL].m_spellInfo->IsMoveAllowedChannel())) {
        return {PlayerbotFight::WISH_STAND, -1, 0.0f};
    }

    return s_fighters[slot].orderUntil > s_now ? s_fighters[slot].order : PlayerbotFight::Order{PlayerbotFight::WISH_NONE, -1, 0.0f};
}

PlayerbotFight::State Look(int32_t slot) {
    PlayerbotFight::State state = {};
    Player* self = At(slot);
    state.enemy = -1;
    state.aim = -1;

    if (!self) {
        return state;
    }

    Unit* enemy = self->GetVictim() ? self->GetVictim() : UnitOf(self->target);
    state.health = self->GetHealthPct() * 0.01f;
    state.power = self->GetPowerPct(self->GetPowerType()) * 0.01f;
    state.enemy = SlotOf(enemy);
    state.form = int32(self->shapeForm);
    state.owlkin = self->shapeForm == FORM_MOONKIN && self->HasAura(81514);
    state.speed = SpeedOf(self);
    Fighter const& mine = s_fighters[slot];
    state.turns = mine.turn.spell != 0;
    state.waits = mine.pending.spell != 0 || (mine.orderUntil > s_now && mine.order.wish == PlayerbotFight::WISH_STAND);

    if (state.turns) {
        state.aim = s_now - mine.turn.began >= JUMP_TURNS && (!mine.turn.cast || s_now < mine.turn.cast + JUMP_HOLDS) ? SlotOf(UnitOf(mine.turn.target)) : -1;
    } else if (mine.aimUntil > s_now) {
        state.aim = mine.aim;
    }

    state.stands = self->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED);
    state.changed = self->IsPolymorphed();
    state.helpless = self->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED);
    state.afraid = self->HasUnitState(UNIT_STATE_FLEEING);
    state.hidden = self->HasStealthAura();
    state.fights = self->IsInCombat();
    const int32 tree = s_fighters[slot].tree;
    state.healer = (self->classID == CLASS_PRIEST && tree != 2) || (self->classID == CLASS_PALADIN && tree == 0) || (self->classID == CLASS_SHAMAN && tree == 2) || (self->classID == CLASS_DRUID && tree == 1);
    return state;
}

char const* TreeOf(int32_t slot) {
    static char const* const names[12][3] = {{}, {"Arms", "Fury", "Protection"}, {"Holy", "Protection", "Retribution"}, {"Beast Mastery", "Marksmanship", "Survival"}, {"Assassination", "Combat", "Subtlety"}, {"Discipline", "Holy", "Shadow"}, {}, {"Elemental", "Enhancement", "Restoration"}, {"Arcane", "Fire", "Frost"}, {"Affliction", "Demonology", "Destruction"}, {}, {"Balance", "Restoration", "Feral"}};
    Player* self = At(slot);
    return self ? names[self->classID][std::clamp(s_fighters[slot].tree, 0, 2)] : "";
}

char const* Thought(int32_t slot) { return At(slot) ? s_fighters[slot].thought.c_str() : ""; }

}
