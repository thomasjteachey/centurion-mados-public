"""What the bots of the realm have learned, for the bots of the client (WoW/Source/Playerbot/Data).

    python export_builds.py <server repository>

For every class and tree the most usual talents among the realm's level 60 bots and what the bot that has them knows,
and the chains of the ranks of all class spells. Only reads the database, through ~/wq.sh on the game box.
"""
import collections, pathlib, re, struct, subprocess, sys

SERVER = pathlib.Path(sys.argv[1])
OUT = pathlib.Path(__file__).resolve().parents[2] / "WoW/Source/Playerbot/Data"
PLINK = r"C:\Program Files\PuTTY\plink.exe"
DB = "centurioncharacters"


def query(sql):
    said = subprocess.run([PLINK, "-agent", "-batch", "brokilodeluxe@192.168.1.226", "~/wq.sh chars"], input=sql, text=True, capture_output=True, check=True).stdout
    return [[int(v) for v in re.findall(r"-?\d+", line)] for line in said.splitlines() if re.match(r"^\|\s*-?\d", line)]


def dbc(name):
    data = (SERVER / "centurion/dbc" / name).read_bytes()
    rows, columns, size, _ = struct.unpack_from("<4I", data, 4)
    return [struct.unpack_from("<%dI" % columns, data, 20 + i * size) for i in range(rows)]


def spec(classID, talents, markers):
    """As DetectClassicClassProfile decides it: 0, 1, 2 or None."""
    first, others = markers[classID]
    for those in (others, first):
        for tree, spell in enumerate(those):
            if spell and spell in talents:
                return tree
    return None


core = (SERVER / "src/server/scripts/Playerbot/Pvp/PlayerbotPvpCore.cpp").read_text(encoding="utf-8")
classes = dict(WARRIOR=1, PALADIN=2, HUNTER=3, ROGUE=4, PRIEST=5, SHAMAN=7, MAGE=8, WARLOCK=9, DRUID=11)
markers = {}
for name, a, b, c, rest in re.findall(r'\{ CLASS_(\w+),\s*(\d+),\s*"[^"]*",\s*(\d+),\s*"[^"]*",\s*(\d+),\s*"[^"]*"([^}]*)\}', core):
    other = [int(v) for v in re.findall(r"\d+", rest)] + [0, 0, 0]
    markers[classes[name]] = ([int(a), int(b), int(c)], other[:3])
assert len(markers) == 9

ranks = {spell: rank + 1 for t in dbc("Talent.dbc") for rank, spell in enumerate(t[4:9]) if spell}
have = collections.defaultdict(set)
classOf = {}
for guid, classID, spell in query(f"SELECT c.guid, c.class, t.spell FROM {DB}.characters c JOIN {DB}.character_talent t ON t.guid=c.guid AND t.talentGroup=c.activeTalentGroup WHERE c.level=60;"):
    have[guid].add(spell)
    classOf[guid] = classID

groups = collections.defaultdict(lambda: collections.defaultdict(list))
for guid, talents in have.items():
    tree = spec(classOf[guid], talents, markers)
    if tree is not None and 45 <= sum(ranks.get(s, 0) for s in talents) <= 51:
        groups[classOf[guid], tree][frozenset(talents)].append(guid)

builds = []
for classID in sorted(markers):
    for tree in range(3):
        those = groups.get((classID, tree))
        if not those:
            print("no bot for class", classID, "tree", tree)
            continue
        talents, guids = max(those.items(), key=lambda item: (len(item[1]), sorted(item[0])))
        builds.append((classID, tree, talents, guids))
known = collections.defaultdict(set)
for guid, spell in query(f"SELECT guid, spell FROM {DB}.character_spell WHERE active=1 AND disabled=0 AND guid IN ({','.join(str(g) for *_, those in builds for g in those)});"):
    known[guid].add(spell)

# What a class has from the start or with a skill is not saved with the character.
given = collections.defaultdict(set)
for row in dbc("SkillLineAbility.dbc"):
    if row[9] in (1, 2) and row[4]:
        for classID in classes.values():
            if row[4] & 1 << (classID - 1):
                given[classID].add(row[2])

chains = query("SELECT first_spell_id, `rank`, spell_id FROM centurionworld.spell_ranks ORDER BY first_spell_id, `rank`;")
chain = collections.OrderedDict()
for first, rank, spell in chains:
    chain.setdefault(first, []).append(spell)

# What a trainer or a quest teaches is mostly a spell that teaches another one, and the realm does not save the outcome with
# every bot. A bot goes to the trainer until there is nothing left: so it has every rank up to its level of whatever a
# trainer goes on with, unless the first one is a talent that it lacks.
SPELL = {row[0]: row for row in dbc("Spell.dbc")}


def taught(spell):
    row = SPELL.get(spell)
    those = [row[116 + i] for i in range(3) if row and row[71 + i] == 36 and row[116 + i]]
    return those or ([spell] if row else [])


assert taught(1283) == [527]                        # Dispel Magic: the columns are where they should be
lessons = collections.defaultdict(set)
for classID, spell in query("SELECT DISTINCT t.Requirement, s.SpellId FROM centurionworld.trainer t JOIN centurionworld.trainer_spell s ON s.TrainerId=t.Id WHERE t.Type=0 AND s.ReqLevel<=60;"):
    lessons[classID].update(taught(spell))
RACIAL = 5                                          # a priest's quests are for one race each: those stay with who has them
for spell, mask in query("SELECT DISTINCT q.RewardSpell, a.AllowableClasses FROM centurionworld.quest_template q JOIN centurionworld.quest_template_addon a ON a.ID=q.ID WHERE a.AllowableClasses<>0 AND q.RewardSpell<>0;"):
    for classID in classes.values():
        if mask == 1 << (classID - 1) and classID != RACIAL:
            lessons[classID].update(taught(spell))
wrapped = {}
header = (SERVER / "src/server/game/Spells/WrappedSpells.h").read_text(encoding="utf-8")
for inner, wrapper in re.findall(r"\{\s*(\d+),\s*(\d+)\s*\}", header):
    wrapped.setdefault(int(inner), int(wrapper))


def learned(classID, talents, spells):
    all = set(spells)
    for spell in lessons[classID]:
        if spell not in ranks:
            all.add(spell)
    for first, those in chain.items():
        if not all.intersection(those) or (first in ranks and first not in talents):
            all.difference_update(those if first in ranks and first not in talents else ())
            continue
        all.update(s for s in those if s in SPELL and SPELL[s][39] <= 60 and s not in ranks)
    return {wrapped.get(s, s) for s in all if SPELL.get(s) and SPELL[s][39] <= 60}
OUT.mkdir(parents=True, exist_ok=True)
head = "// Made by Tools/playerbot/export_builds.py from the realm's own bots. Not to be edited by hand.\n"


def numbers(values):
    text, line = "", "   "
    for value in values:
        if len(line) > 110:
            text, line = text + line + "\n", "   "
        line += f" {value},"
    return text + line + "\n"


with open(OUT / "PlayerbotBuilds.inl", "w", newline="\n") as f:
    f.write(head + "// class, tree (as the bots count them), number of talents, number of spells, then those.\nstatic const int BUILDS[] = {\n")
    for classID, tree, talents, guids in builds:
        guid = max(guids, key=lambda g: (len(known[g]), g))
        spells = learned(classID, talents, known[guid] | given[classID]) - talents
        f.write(f"    // class {classID}, tree {tree}: {len(guids)} bots have these talents\n    {classID}, {tree}, {len(talents)}, {len(spells)},\n" + numbers(sorted(talents)) + numbers(sorted(spells)))
        print(f"class {classID} tree {tree}: {len(guids)} alike, {len(talents)} talents, {len(spells)} spells")
    f.write("    0\n};\n")
with open(OUT / "PlayerbotRanks.inl", "w", newline="\n") as f:
    f.write(head + "// The ranks of a spell from the first to the last, then 0.\nstatic const int RANKS[] = {\n")
    f.write(numbers([v for those in chain.values() for v in those + [0]]) + "};\n")
    f.write("\n// A spell that only casts another one, and that one.\nstatic const int WRAPPED[] = {\n")
    first = {}
    for inner, wrapper in wrapped.items():
        first.setdefault(wrapper, inner)
    f.write(numbers([v for pair in sorted(first.items()) for v in pair] + [0]) + "};\n")
print(len(chain), "chains")
