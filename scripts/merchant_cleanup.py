"""Evaluate the active character's bags. Use --sell to vendor confirmed downgrades."""
import argparse
import hashlib
import time
from collections import Counter
from functools import lru_cache
from pathlib import Path
import json
import sqlite3

from gear_comparison import compare
from stash_open import BRIDGE, Bridge, IA, LOCAL, backup


def catalog(db):
    @lru_cache(maxsize=None)
    def lookup(record):
        return {key: text or number for key, text, number in db.execute(
            "SELECT s.Stat,s.TextValue,s.val1 FROM DatabaseItem_v2 b "
            "JOIN DatabaseItemStat_v2 s USING(id_databaseitem) "
            "WHERE b.baserecord=? COLLATE NOCASE", (record,))}
    return lookup


# These fields describe presentation, price and requirements of a plain armor base.
BASE_FIELDS = set("""templateName Class FileDescription actorHeight actorRadius armorClassification
armorFemaleMesh armorMaleMesh attributeScalePercent baseTexture bitmap bumpTexture castsShadows
characterBaseAttackSpeedTag defensiveProtection dropSound dropSound3D dropSoundWater
itemClassification itemCostName itemLevel itemNameTag itemStyleTag maxTransparency mesh
outlineThickness physicsFriction physicsMass scale levelRequirement""".split())


def decision(item, worn, profile, lookup):
    record = item["record"]
    if item["stack"] != 1 or item["component"] or item["augment"]:
        return "keep"
    if record in profile["reserveRecords"] or record in {r[0] for r in worn}:
        return "keep"
    base = lookup(record)
    slot = base.get("Class", "")
    if not isinstance(slot, str) or not slot.startswith("ArmorProtective_"):
        return "review"
    parts = [lookup(item[k]) for k in ("record", "prefix", "suffix") if item[k]]
    if any(any("pet" in key.lower() or key.startswith(("augmentSkill", "augmentMastery"))
               or key == "itemSkillName" for key in part) for part in parts):
        return "keep"
    if item["prefix"] or item["suffix"] or base.get("itemClassification") != "Common":
        return "review"
    armor = base.get("defensiveProtection", 0)
    if base.keys() - BASE_FIELDS or not armor:
        return "review"
    for equipped in worn:
        other = lookup(equipped[0])
        if other.get("Class") == slot and other.get("defensiveProtection", 0) > armor * 1.5:
            return "sell"
    return "review"


def shop(bridge):
    state = bridge.invoke("merchant.state")
    nearby = [r for r in bridge.invoke("merchant.nearby") if 0 <= r[2] < 5]
    if state["open"]:
        return state if any(r[0] == state["market"] for r in nearby) else None
    ellis = [r for r in nearby if r[1].endswith("/_merchanttbl_faction_devilscrossing.dbr")]
    if len(ellis) == 1 and ellis_trade_visible():
        return dict(state, open=True, market=ellis[0][0])
    return None


def ellis_trade_visible():
    from PIL import Image, ImageChops, ImageStat
    import os
    import subprocess
    import tempfile
    with tempfile.TemporaryDirectory(dir=os.environ.get("XDG_RUNTIME_DIR")) as folder:
        frame = Path(folder) / "shop.png"
        subprocess.run(["gamescopectl", "screenshot", str(frame)], check=True, timeout=3,
                       env=dict(os.environ, GAMESCOPE_WAYLAND_DISPLAY="gamescope-0"))
        for _ in range(20):
            try:
                with Image.open(frame) as img, Image.open(Path(__file__).with_name("ellis-trade-title.png")) as ref:
                    crop = img.convert("RGB").crop((327,110,425,152))
                    return max(ImageStat.Stat(ImageChops.difference(crop, ref)).mean) < 5
            except OSError:
                time.sleep(.05)
        return False


def allocated_build(db, ranks, lookup):
    """Resolve the current skill allocation to game records for this snapshot."""
    tags = [tag for tag, rank in ranks.items() if rank["level"] > 0]
    if not tags:
        return {"skillRecords": set(), "summons": set()}
    placeholders = ",".join("?" for _ in tags)
    records = {row[0].lower() for row in db.execute(
        "SELECT DISTINCT b.baserecord FROM DatabaseItemStat_v2 s JOIN DatabaseItem_v2 b "
        "USING(id_databaseitem) WHERE s.stat='skillDisplayName' AND s.textvalue IN (" +
        placeholders + ") AND b.baserecord LIKE 'records/skills/playerclass%'", tags)}
    summons = {record for record in records if lookup(record).get("spawnObjects")}
    return {"skillRecords": records, "summons": summons}


def pet_build_role(parts, profile):
    # Inspect every affix before deciding that an item belongs to another build.
    keys = {key for part in parts for key in part}
    skills = {str(value).lower() for part in parts for key, value in part.items()
              if key.startswith("augmentSkillName")}
    allocation = profile["allocation"]
    own_skill = bool(skills & allocation["skillRecords"])
    pet_relevant = bool(allocation["summons"]) and any("pet" in key.lower() for key in keys)
    if own_skill or pet_relevant:
        return "build_review"
    if any(key.startswith("augmentMastery") for key in keys):
        return "review_mastery"
    if any(path in skill for skill in skills for path in profile["masteryPaths"]):
        return "build_review"
    if any(key.startswith("itemSkill") for key in keys):
        return "review_granted_skill"
    if skills:
        return "future_build_review"
    return None


def classify(item, worn, profile, lookup, db):
    verdict = decision(item, worn, profile, lookup)
    if verdict == "sell":
        return verdict
    if not item["record"].startswith("records/items/gear"):
        return "supplies"
    if item["record"] in profile["reserveRecords"] or item["component"] or item["augment"]:
        return "keep"
    records = [item[k] for k in ("record", "prefix", "suffix") if item[k]]
    parts = [lookup(record) for record in records]
    if not all(parts):
        return "review"
    if item["record"] in {row[0] for row in worn}:
        return "compare_equipped_rolls"
    role = pet_build_role(parts, profile)
    if role == "future_build_review":
        stored = db.execute(
            "SELECT 1 FROM PlayerItem WHERE baserecord=? AND coalesce(PrefixRecord,'')=? "
            "AND coalesce(SuffixRecord,'')=? AND Mod='' AND IsHardcore=0 LIMIT 1",
            tuple(item[k] for k in ("record", "prefix", "suffix"))).fetchone()
        return "compare_stored_rolls" if stored else "future_build_review"
    return role or verdict


def marked_for_sale(item, character, profile):
    return (item["fingerprint"] in profile.get("sellFingerprints", {}).get(character, [])
            and item["stack"] == 1 and not item["component"] and not item["augment"])


def run(bridge, db, profile, sell):
    if not bridge.refresh():
        raise RuntimeError("Load a character to evaluate carried gear")
    character = bridge.context["characterId"]
    session = bridge.context["generation"]
    skills = bridge.invoke("skills.snapshot")["skills"]
    if not set(profile["requiredMasteryTags"]) <= {s["tag"] for s in skills if s["level"]}:
        raise RuntimeError("The active character does not match the build profile")
    lookup = catalog(db)
    def bags():
        return bridge.invoke("inventory.snapshot")["items"]
    worn = bridge.invoke("equipment.records")
    items = bags()
    ranks = {r["tag"]: r for r in bridge.invoke("skills.ranks")["skills"]}
    profile = dict(profile, allocation=allocated_build(db, ranks, lookup))
    comparisons = []
    groups = Counter()
    selected = []
    for item in items:
        verdict = classify(item, worn, profile, lookup, db)
        if marked_for_sale(item, character, profile):
            verdict = "sell"
        comparisons.append({"fingerprint":item["fingerprint"], "record":item["record"], "decision":verdict,
                            "comparison":compare(item,worn,lookup,ranks)})
        groups[verdict] += 1
        if verdict == "sell":
            selected.append(item)
    from tempfile import NamedTemporaryFile
    with NamedTemporaryFile(mode="w", dir=LOCAL, delete=False) as report:
        json.dump({"character":character,"items":comparisons},report)
    Path(report.name).replace(LOCAL / "last-cleanup.json")
    print(json.dumps({"character": character, "build": profile["build"], "items": groups}), flush=True)
    if not sell or not selected:
        return
    if not shop(bridge):
        raise RuntimeError("The bridge cannot confirm an open merchant trade")
    backup()
    sold = iron = 0
    try:
        for item in selected:
            if not bridge.refresh() or (character, session) != (
                    bridge.context["characterId"], bridge.context["generation"]):
                raise RuntimeError("Active character or world changed")
            current = bags()
            keys = ("record", "prefix", "suffix")
            matches = [i for i in current if all(i[k] == item[k] for k in keys)]
            if len(matches) != 1 or any(matches[0][k] != item[k] for k in ("itemId", "fingerprint")):
                continue
            if not marked_for_sale(matches[0], character, profile) and decision(matches[0], bridge.invoke("equipment.records"), profile, lookup) != "sell":
                continue
            state = shop(bridge)
            if not state:
                raise RuntimeError("Merchant trade could no longer be confirmed")
            bridge.invoke("merchant.sell_carried", {"market": state["market"], **{k:item[k] for k in keys}})
            paid = bridge.invoke("merchant.state")["iron"] - state["iron"]
            if paid <= 0 or any(i["itemId"] == item["itemId"] for i in bags()):
                raise RuntimeError("Sale outcome uncertain. Batch stopped")
            sold += 1
            iron += paid
    finally:
        print(json.dumps({"verifiedSales": sold, "iron": iron}), flush=True)
        if sold and bridge.refresh() and (character, session) == (
                bridge.context["characterId"], bridge.context["generation"]):
            sorts = ("inventory.sort_main", "inventory.sort_side", "inventory.sort_second_side")
            for bag in sorted({i["bag"] for i in items}):
                if 0 <= bag < len(sorts):
                    bridge.invoke(sorts[bag])


def watch():
    connection = None
    loaded = None
    previous = None
    while True:
        try:
            if connection is None:
                connection = Bridge()
            if connection.refresh():
                key = (connection.session, connection.context["characterId"], connection.context["generation"])
                if loaded != key:
                    for filename in ("GdiaMerchantState2.dll", "GdiaBagSales3.dll"):
                        digest = hashlib.sha256((BRIDGE / "modules" / filename).read_bytes()).hexdigest()
                        try:
                            connection.invoke("agent.load_module", {"file": filename, "sha256": digest})
                        except RuntimeError as exc:
                            if str(exc) != "agent.load_module rejected":
                                raise
                    loaded = key
                state = shop(connection)
                opening = (key, state["market"]) if state else None
                if opening and opening != previous:
                    previous = opening
                    with sqlite3.connect(f"file:{IA}/data/userdata.db?mode=ro", uri=True) as db:
                        run(connection, db, json.loads((LOCAL / "stash-profile.json").read_text()), True)
                else:
                    previous = opening
            else:
                previous = None
        except Exception as exc:
            print("Merchant watcher:", exc, flush=True)
            connection = None
        time.sleep(2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--sell", action="store_true")
    mode.add_argument("--watch", action="store_true")
    args = parser.parse_args()
    if args.watch:
        watch()
    else:
        with sqlite3.connect(f"file:{IA}/data/userdata.db?mode=ro", uri=True) as db:
            run(Bridge(), db, json.loads((LOCAL / "stash-profile.json").read_text()), args.sell)
