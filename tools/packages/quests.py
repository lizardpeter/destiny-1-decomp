#!/usr/bin/env python3
"""The quest lines (their steps, progress counter and abandoned flag) and the vendor conversations that offer one.

    python3 -I tools/packages/quests.py <eboot.bin> <packages dir> [out dir]

A quest line is an item definition (item_table.py) with a block at +0x40 (relative offset): a list of its steps at the block's
start (vendor_sales.rows: 8-byte rows {i32 value, u32 item index}), then at +0x10 the i16 unlock counter that holds the
value of the step the character is at (0: never offered an answer) and at +0x12 the i16 unlock flag of a line that was declined
or abandoned. That the counter and the flag are these is seen in the Abandoned Quest Kiosk (vendor 34): it sells each step's item
for nothing, on the condition that the counter is the step's value and the flag is on.

A vendor definition (vendor_table.py) lists its conversations at +0x38, 0x28 bytes each: +0x00 the condition it is up under (an
unlock expression, 8-byte instructions {u8 op, i32 operand}), +0x10 its answers, 0x18 bytes each, i16 +0x12 the row of the
reward bundles an answer executes. Retail clients do not have that table (root +0x3f8 is -1). A conversation whose condition says
a line's counter is 0 (op 10 the counter, 11 the number 0, 8 equal) offers that line; its first answer takes it, and a second one
declines it: the offers with one answer have no other.

Writes (default analysis/ps4-0133/investment/):

    quests.tsv         item (the line's index in items.tsv), counter, abandoned, steps (value:item index, comma-separated),
                       rewards (as below: what the whole line pays)
    quest_offers.tsv   vendor, conversation (as request 0x388 names them), quest (the line's item index), answers (how many)
    quest_talks.tsv    vendor, conversation, item: the step's item the conversation ends
    quest_items.tsv    every item with goals (quest steps and bounties):
        item           its index
        all            1: every goal has to be met, 0: one is enough
        by_itself      1: it ends as soon as they are (0026ea60); 0: the player hands it in (0026ebf0)
        targets        how much each goal takes, comma-separated
        goals          what counts for each, as far as the backend can tell, comma-separated: see goal()
        rewards        item index:amount, comma-separated; 0: which, but not how much

An item with goals has a block at +0x20: the list of its goals (u16 rows of the objective table, root +0x2c8), and at +0x14 `all` and
+0x15 `by_itself`. A goal is 0x40 bytes: i16 +0x04 its counter, i32 +0x20 the target. Rewards are the six {u16 item, i32 amount} after the
class word 0x80801908. What a goal counts is the server's: the client's data has no rule for it, only text. goal() reads it from
the item's description and the goal's identifier in Bungie's manifest (docs/bungie-manifest.md).

Generated output: never edit it, re-run this.
"""
import json
import re
import sqlite3
import struct
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tiger  # noqa: E402
import vendor_table  # noqa: E402
from vendor_sales import rows  # noqa: E402

COUNTER, NUMBER, EQUAL = 10, 11, 8
REWARDS = 0x80801908
OBJECTIVES = 0x80a5ffbf


def line(data):
    """(counter, abandoned flag, [(value, item index)]) of one item definition, or None: not a quest line."""
    offset = struct.unpack_from("<q", data, 0x40)[0]
    if not offset:
        return None
    at = 0x40 + offset
    steps = [struct.unpack_from("<iI", data, r) for r in rows(data, at, 8)]
    return (*struct.unpack_from("<hh", data, at + 0x10), steps)


def goals(data, objectives):
    """(all, by itself, [(counter, target)]) of one item definition, or None: it has none."""
    offset = struct.unpack_from("<q", data, 0x20)[0]
    if not offset:
        return None
    at = 0x20 + offset
    each = [objectives[struct.unpack_from("<H", data, r)[0]] for r in rows(data, at, 2)]
    return (data[at + 0x14], data[at + 0x15], each) if each else None


def rewards(data):
    at = data.find(struct.pack("<I", REWARDS))
    pairs = [struct.unpack_from("<Hxxi", data, at + 8 + 8 * i) for i in range(6)] if at >= 0 else []
    return [(item, amount) for item, amount in pairs if item != 0xffff]


def manifest():
    """The item, goal, activity and activity type definitions of Bungie's manifest, by hash."""
    archive = next(f for f in (vendor_table.INVESTMENT.parents[1] / "research" / "bungie-manifest" / "en").iterdir() if zipfile.is_zipfile(f))
    with zipfile.ZipFile(archive) as z, tempfile.NamedTemporaryFile() as f:
        f.write(z.read(z.namelist()[0]))
        f.flush()
        db = sqlite3.connect(f.name)
        table = lambda t: {h & 0xffffffff: json.loads(j) for h, j in db.execute(f"select * from Destiny{t}Definition")}
        return table("InventoryItem"), table("Objective"), table("Activity"), table("ActivityType")


def plain(name):
    """An activity's name as the quests' texts have it: "The Will of Crota" is the strike "Will of Crota"."""
    return re.sub(r"^(the|a|an) ", "", re.sub(r"[^a-z0-9 ]", "", name.lower())).strip()


# as the texts name them: the destinations of Bungie's manifest
PLACES = {
    "cosmodrome": [0x932015bb, 0xca4054be], "moon": [0xfc59aedb], "venus": [0x1ee87f3b],
    "mars": [0xf2c46d67], "dreadnaught": [0xacb9c59e],
}
HOW = {
    "auto rifles?": "auto_rifle", "hand cannons?": "hand_cannon", "pulse rifles?": "pulse_rifle", "scout rifles?": "scout_rifle",
    "fusion rifles?": "fusion_rifle", "shotguns?": "shotgun", "sniper rifles?": "sniper_rifle", "sidearms?": "sidearm",
    "machine guns?": "machine_gun", "rocket launchers?": "rocket_launcher", "swords?": "sword",
    "primary": "primary", "special": "special", "heavy": "heavy", "abilit(?:y|ies)": "ability",
    "precision(?: shots| damage)?": "precision", "attachable grenades?": "attached+how=grenade", "grenades?": "grenade",
    "melee": "melee", "super": "super",
}
SAID = "get kills? kill killed defeat defeated enemies enemy foes with using use to a an the weapons? any your of from attacks? damage in on and".split()


def kill(text, places):
    """The kills a text asks for: `kill:` and conditions joined with +, each of which has to be true: `how=<kind>` (kill_tags.tsv; a|b: one
    of them), `element=<arc, solar or void>`, `weapon` (no ability), `victim=<race or major>`, `in=<activity row>/...`, `deathless` (a death starts it over), `streak=<n>/<seconds>` (each
    time that many come in so long). None when anything of the text is not understood."""
    t = re.sub(r"[.,]", "", text.lower()).strip()
    if not re.match(r"(rapidly )?(get|kill|defeat|use)\b", t):
        return None
    out = []

    def take(pattern, said):
        nonlocal t
        if m := re.search(r"\b" + pattern + r"\b", t):
            t = t[:m.start()] + " " + t[m.end():]
            out.append(said(m))
    take(r"get (\d+) kills within (\d+) seconds(?: \d+ times)?", lambda m: f"streak={m[1]}/{m[2]}")
    take(r"(?:without dying|death resets your progress)", lambda m: "deathless")
    take(r"(?:your )?(?:arc blade|golden gun|fist of havoc|nova bomb) grenade or melee attack", lambda m: "how=super|grenade|melee")
    take(r"(arc|solar|void) weapons?", lambda m: f"element={m[1]}+weapon")
    take(r"(arc|solar|void)", lambda m: f"element={m[1]}")
    take(r"(fallen|hive|vex|cabal|taken)", lambda m: f"victim={m[1]}")
    take(r"(?:majors?(?: (?:or|and) ultras)?|powerful)", lambda m: "victim=major")
    for place, rows_ in places.items():
        take(place, lambda m: "in=" + "/".join(map(str, rows_)))
    for word, kind in HOW.items():
        take(word, lambda m: f"how={kind}")
    left = re.sub(r"\b(\d+|" + "|".join(SAID) + r")\b", "", t).strip()
    return "kill:" + "+".join(out) if out and not left else None


def goal(item, objective, by_name, by_type, places):
    """What counts for a goal: `level:<n>`, `activity:<row>/<row>/...` (one of them completed), `salvage:<weapon type>` (a rare or
    legendary one dismantled), `equip:weapon` or `equip:armour`, `bounty` (one handed in), `kill:<conditions>` (see kill()), or `-`:
    not known, or nothing the backend sees."""
    text = item.get("itemDescription", "").replace("\n", " ")
    name = objective.get("contentIdentifier", "")
    shown = objective.get("displayDescription") or ""
    last = name.rsplit(".", 1)[-1]
    if m := re.search(r"Reach Level (\d+)", text):
        return f"level:{m[1]}"
    if name.startswith("r1_s4_quests.bounty_nux.complete_a_bounty."):
        return "bounty"
    if last in ("weapon_nux", "armor_nux"):
        return "equip:weapon" if last == "weapon_nux" else "equip:armour"
    if m := re.search(r"Dismantle Rare or Legendary ([A-Z][A-Za-z ]+?)s to salvage", text):
        return f"salvage:{m[1]}"
    goals = len(item.get("objectiveHashes", []))
    if name.startswith("r1_s4_quests.strikes1."):  # (the Vanguard's own: any strike, a heroic one, a Nightfall)
        kind = {"marmoset": "strike", "heroics": "heroic", "nightfall": "nightfall"}.get(name.split(".")[2])
        return "activity:" + "/".join(map(str, by_type[kind])) if kind else "-"
    if "Ward" not in shown + text and "Radiance" not in shown and (k := kill(text if goals == 1 else shown, places)):
        return k
    if goals == 1 and objective.get("completionValue") == 1 and "Friend" not in text and "allotted" not in text:
        named = re.findall(r'"([^"]+)"', text)
    else:
        named = re.findall(r'"([^"]+)"', shown) if "time" not in shown else []
        named += [shown] if plain(shown) in by_name else []
    found = sorted({row for n in named for row in by_name.get(plain(n), [])})
    return "activity:" + "/".join(map(str, found)) if found else "-"


def conversations(data):
    """[(counters that have to be 0, number of answers, [(counter, value) it has to be])] of one vendor definition."""
    out = []
    for e in rows(data, 0x38, 0x28):
        ops = [struct.unpack_from("<Bxxxi", data, r) for r in rows(data, e, 8)]
        zero = [a[1] for a, b, c in zip(ops, ops[1:], ops[2:]) if a[0] == COUNTER and b == (NUMBER, 0) and c[0] == EQUAL]
        at = [(a[1], b[1]) for a, b, c in zip(ops, ops[1:], ops[2:]) if a[0] == COUNTER and b[0] == NUMBER and b[1] and c[0] == EQUAL]
        out.append((zero, len(rows(data, e + 0x10, 0x18)), at))
    return out


def main():
    pkgs = tiger.Packages(sys.argv[2], sys.argv[1])
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else vendor_table.INVESTMENT
    items = [r.split("\t") for r in (vendor_table.INVESTMENT / "items.tsv").read_text().splitlines() if r[0].isdigit()]
    lines = {int(r[0]): q for r in items if (q := line(pkgs.read(int(r[2], 16))))}
    of_counter = {q[0]: i for i, q in lines.items()}
    head = "# GENERATED by tools/packages/quests.py. Do not edit."
    text = [head, "item\tcounter\tabandoned\tsteps\trewards"]
    paid = {i: rewards(pkgs.read(next(int(r[2], 16) for r in items if int(r[0]) == i))) for i in lines}
    text += [f"{i}\t{c}\t{f}\t" + ",".join(f"{v}:{s}" for v, s in steps) + "\t" + ",".join(f"{a}:{n}" for a, n in paid[i])
             for i, (c, f, steps) in lines.items()]
    (out / "quests.tsv").write_text("\n".join(text) + "\n")
    talks = [head, "vendor\tconversation\titem"]
    offers = [head, "vendor\tconversation\tquest\tanswers"]
    for vendor, (_, definition) in enumerate(vendor_table.vendor_list(pkgs.read(vendor_table.VENDOR_LIST))):
        for n, (zero, answers, at) in enumerate(conversations(pkgs.read(definition))):
            quest = [of_counter[c] for c in zero if c in of_counter]
            if quest and answers:
                offers.append(f"{vendor}\t{n}\t{quest[0]}\t{answers}")
            step = [i for c, value in at if c in of_counter for v, i in lines[of_counter[c]][2] if v == value]
            if step and answers:
                talks.append(f"{vendor}\t{n}\t{step[0]}")
    (out / "quest_offers.tsv").write_text("\n".join(offers) + "\n")
    (out / "quest_talks.tsv").write_text("\n".join(talks) + "\n")
    table = pkgs.read(OBJECTIVES)
    objectives = [(struct.unpack_from("<h", table, r + 4)[0], struct.unpack_from("<i", table, r + 0x20)[0]) for r in rows(table, 8, 0x40)]
    texts, named, activities, types = manifest()
    by_name, by_type = {}, {"strike": [], "heroic": [], "nightfall": []}
    places = {place: [] for place in PLACES}
    for r in (vendor_table.INVESTMENT.parent / "activities" / "activities.tsv").read_text().splitlines():
        if r[0].isdigit():
            row, hash_ = r.split("\t")[:2]
            a = activities.get(int(hash_, 16), {})
            if plain(a.get("activityName", "")):
                by_name.setdefault(plain(a["activityName"]), []).append(int(row))
            kind = types.get(a.get("activityTypeHash"), {}).get("identifier", "").upper()
            for place, hashes in PLACES.items():
                if a.get("destinationHash") in hashes:
                    places[place].append(int(row))
            for k in ("strike", "heroic", "nightfall"):
                if k.upper() in kind or k == "strike" and "NIGHTFALL" in kind or k == "heroic" and "STRIKE_WEEKLY" in kind:
                    by_type[k].append(int(row))
    places["any strike playlist"] = sorted(set(by_type["strike"] + by_type["heroic"] + by_type["nightfall"]))
    held = [head, "item\tall\tby_itself\ttargets\tgoals\trewards"]
    pays = {int(r[0]): rewards(pkgs.read(int(r[2], 16))) for r in items}
    for r in items:
        if g := goals(pkgs.read(int(r[2], 16)), objectives):
            text = texts.get(int(r[1]), {})
            what = [goal(text, named.get(h, {}), by_name, by_type, places) for h in text.get("objectiveHashes", [])]
            what += ["-"] * (len(g[2]) - len(what))
            held.append(f"{r[0]}\t{g[0]}\t{g[1]}\t" + ",".join(str(t) for _, t in g[2]) + "\t" + ",".join(what[:len(g[2])]) + "\t"
                        + ",".join(f"{i}:{n}" for i, n in pays[int(r[0])]))
    (out / "quest_items.tsv").write_text("\n".join(held) + "\n")
    print(f"{len(lines)} quest lines, {len(offers) - 2} offers, {len(talks) - 2} talks, {len(held) - 2} items with goals -> {out}")


if __name__ == "__main__":
    main()
