"""Takes over the bots' decisions from the server, byte for byte.

    python sync.py <server repository> [commit, default origin/CENTURION]     copies them
    python sync.py <server repository> [commit] --check                       says whether they are still the same

The files of WoW/Source/Playerbot/Shared are the server's own and are only ever changed there. Host/PlayerbotHostEnums.h
is put together from the enums and constants of headers that need the whole server otherwise. After a sync build and run
Tools/playerbot/test (see its first lines): a server function the bots have begun to use is missing in Host/ then.
"""
import pathlib, re, subprocess, sys

args = [a for a in sys.argv[1:] if a != "--check"]
check = "--check" in sys.argv
server = args[0]
commit = subprocess.run(["git", "-C", server, "rev-parse", args[1] if len(args) > 1 else "origin/CENTURION"], capture_output=True, text=True, check=True).stdout.strip()
root = pathlib.Path(__file__).resolve().parents[2] / "WoW/Source/Playerbot"

PVP = "src/server/scripts/Playerbot/Pvp/"
FILES = [PVP + "Playerbot" + n for n in ("PvpCore.cpp", "PvpCore.h", "CtfCoordinator.h", "Forever.h", "ForeverSelectors.inl", "NodeCoordinator.h",
                                         "ObjectiveCoordinator.h", "PvpClassActions.h", "RandomBotParticipation.h", "SharedStateGuard.h", "DefensiveForm.h", "JumpTurn.h",
                                         "JumpTurnMath.h", "TravelRoutes.h")]
FILES += ["src/server/scripts/Playerbot/Pve/PlayerbotPveManager.h", "src/server/shared/SharedDefines.h", "src/server/shared/DataStores/DBCEnums.h",
          "src/server/game/Entities/Unit/UnitDefines.h", "src/server/game/Spells/Auras/SpellAuraDefines.h", "src/server/game/Entities/Item/ItemDefines.h",
          "src/server/game/Entities/Pet/PetDefines.h", "src/common/Define.h", "src/common/CompilerDefs.h", "src/common/Utilities/EnumFlag.h",
          "src/server/game/Miscellaneous/DispelMemory.h"]
ENUMS = ["CurrentSpellTypes", "UnitState", "WeaponAttackType", "TypeID", "InventorySlots", "EquipmentSlots", "InventoryPackSlots", "PlayerFlags", "PlayerSpellState",
         "DuelState", "EnchantmentSlot", "InventoryType", "ItemClass", "ItemSubclassWeapon", "ItemSubclassArmor", "ItemSpelltriggerType", "BattlegroundStatus",
         "SpellInterruptFlags", "SpellChannelInterruptFlags", "SpellAuraInterruptFlags", "CreatureFlagsExtra", "ProcFlags"]
CONSTANTS = ["MAX_ITEM_PROTO_SPELLS", "MAX_CREATURE_SPELLS", "MAX_SUMMON_SLOT", "INVENTORY_SLOT_BAG_0", "MINUTE", "IN_MILLISECONDS", "SUMMON_SLOT_TOTEM",
             "SUMMON_SLOT_TOTEM_EARTH", "SUMMON_SLOT_TOTEM_WATER", "SUMMON_SLOT_TOTEM_AIR", "SUMMON_SLOT_TOTEM_FIRE", "PLAYER_MAX_BATTLEGROUND_QUEUES",
             "TAKEN_HIT_PROC_FLAG_MASK", "IMMUNE_TO_MOVEMENT_IMPAIRMENT_AND_LOSS_CONTROL_MASK"]


def show(path):
    return subprocess.run(["git", "-C", server, "show", f"{commit}:{path}"], capture_output=True, check=True).stdout


wanted = {root / "Shared" / pathlib.PurePosixPath(f).name: show(f) for f in FILES}
text = "// Made by Tools/playerbot/sync.py out of the server's headers. Not to be edited by hand.\n#pragma once\n"
places = subprocess.run(["git", "-C", server, "grep", "-hE", "--heading", "--name-only", "^enum (class )?(" + "|".join(ENUMS) + r")\b[^;]*$", commit, "--", "src/server/game/*.h", "src/server/shared/*.h"], capture_output=True, text=True).stdout.split()
sources = [show(p.split(":", 1)[1]).decode("utf-8").replace("\r\n", "\n") for p in dict.fromkeys(places)]
taken = "\n".join(data.decode("utf-8", "replace") for data in wanted.values())
for name in ENUMS:
    if re.search(r"^enum (class )?" + name + r"\b[^;{]*\{", taken.replace("\r\n", "\n"), re.M):
        continue
    found = next(filter(None, (re.search(r"^enum (class )?" + name + r"\b[^;{]*\{.*?^\};", source, re.M | re.S) for source in sources)), None)
    assert found, f"no enum {name}"
    text += found.group(0) + "\n"
found = subprocess.run(["git", "-C", server, "grep", "-hE", r"^\s*(#define|(static )?(inline )?constexpr \w+)\s+(" + "|".join(CONSTANTS) + r")\b", commit, "--", "src/server/game", "src/server/shared", "src/common"], capture_output=True, text=True).stdout
seen = set()
for line in found.splitlines():
    name = next(c for c in sorted(CONSTANTS, key=len, reverse=True) if re.search(rf"\b{c}\b", line))
    if name not in seen and not line.rstrip().endswith("\\"):
        seen.add(name)
        text += line.strip() + "\n"
wanted[root / "Host/PlayerbotHostEnums.h"] = text.replace("\r\n", "\n").encode()
wanted[root / "Shared/COMMIT"] = (commit + "\n").encode()

lines = lambda data: data.replace(b"\r\n", b"\n")
different = [p.name for p, data in wanted.items() if p.name != "COMMIT" and (not p.exists() or lines(p.read_bytes()) != lines(data))]
if check:
    print("the same as", commit[:10] if not different else f"{commit[:10]} but for: {', '.join(different)}")
    sys.exit(bool(different))
for path, data in wanted.items():
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)
print(f"{commit[:10]}: {len(different)} of {len(wanted) - 1} files were different;", "constants not found:", sorted(set(CONSTANTS) - seen))
