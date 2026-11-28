"""Compare database stat values on carried and equipped gear for the active build."""
from collections import Counter


def slot(record):
    parts = record.split("/")
    if len(parts) < 4 or not parts[2].startswith("gear"):
        return None
    if parts[2] == "gearshields":
        return "offhand"
    if parts[2] == "gearaccessories":
        return parts[3]
    if parts[2] == "gearweapons":
        weapon = parts[3]
        return "offhand" if weapon in ("focus", "shields") else (
            "twohand" if "2h" in weapon else "onehand")
    return parts[2]


def stats(records, lookup):
    values = Counter()
    special = set()
    for record in filter(None, records):
        part = lookup(record)
        if not part:
            special.add("missing:" + record)
        for key, value in part.items():
            if key.startswith("augmentSkillName"):
                index = key[len("augmentSkillName"):]
                tag = lookup(value).get("skillDisplayName")
                if tag:
                    values["skill:" + tag] += part.get("augmentSkillLevel" + index, 0)
                else:
                    special.add("unresolved skill:" + str(value))
            elif key == "petBonusName":
                pet = lookup(value)
                if not pet:
                    special.add("missing pet bonus:" + value)
                for name, amount in pet.items():
                    if name.startswith("petconversion"):
                        special.add(name + "=" + str(amount))
                    elif name.startswith(("petoffensive", "petcharacter", "petdefensive")) and isinstance(amount, (float, int)):
                        values[name] += amount
            elif key.startswith(("itemSkillName", "augmentMastery", "conversion", "itemSet")):
                special.add(key + "=" + str(value))
            elif isinstance(value, (float, int)) and key.startswith(("character","defensive","offensive","skillCooldown","skillMana")):
                values[key] += value
    return values, special


def compare(item, worn, lookup, ranks):
    location = slot(item["record"])
    if not location:
        return []
    candidate, effects = stats([item[k] for k in ("record","prefix","suffix","component","augment")], lookup)
    output = []
    alternatives = [[gear] for gear in worn if slot(gear[0]) == location]
    if location == "twohand" and not alternatives:
        displaced = [gear for gear in worn if slot(gear[0]) in ("onehand", "offhand")]
        if displaced:
            alternatives.append(displaced)
    for displaced in alternatives:
        equipped, current_effects = stats(
            [record for gear in displaced for record in gear], lookup)
        delta = candidate.copy()
        delta.subtract(equipped)
        changes = {k:round(v, 3) for k,v in delta.items() if abs(v) > .0001}
        skills = {}
        for key, difference in changes.items():
            if not key.startswith("skill:"):
                continue
            rank = ranks.get(key.removeprefix("skill:"))
            if rank:
                total = rank["level"] + rank["bonus"] + difference
                skills[key.removeprefix("skill:")] = {"effectiveAfter":min(total,rank["cap"]),
                                     "effectiveBefore":rank["effective"],
                                     "excessAfter":max(0,total-rank["cap"])}
        output.append({"versus":displaced,"databaseDeltas":changes,"skillRanks":skills,
                       "effectsGained":sorted(effects-current_effects),
                       "effectsLost":sorted(current_effects-effects)})
    return output
