"""Conservative external proposals over typed, complete evidence; no game access."""
from __future__ import annotations

import hashlib
from pathlib import Path

from .integration_protocol import (BOOL, DOMAIN_SCHEMAS, ITEM, OPAQUE, ProtocolError, array, canonical,
                                   decode, integer, obj, string, validate, validate_domain)


TEXTS = array(string(256), 128)
EVIDENCE = obj(itemId=OPAQUE, fingerprint=string(128), name=string(256), complete=BOOL,
               traits=TEXTS, masteries=TEXTS,
               conversions=array(obj(skill=string(256), **{"from": string(64), "to": string(64)}), 128))
BUNDLE = obj(inventory=obj(items=array(ITEM, 256)), equipment=obj(items=array(ITEM, 64)),
             storage=obj(complete=BOOL, items=array(ITEM, 256)),
             characterComplete=BOOL, character=DOMAIN_SCHEMAS["character"],
             evidence=array(EVIDENCE, 576), favorites=array(OPAQUE, 576))
TRAITS = frozenset({"set", "monster_infrequent", "double_rare", "ascendant", "pet"})
NAMED = frozenset({"salt bag", "marrow band", "mark of broken oaths"})
MASTERIES = frozenset({"occultist", "necromancer"})
EQUIPMENT_TYPES = frozenset({"armor", "weapon", "shield", "offhand", "ring", "amulet", "medal", "relic"})


class PolicyEngine:
    def __init__(self, path: Path):
        self.path = path

    def _load(self):
        try:
            with self.path.open("rb") as stream:
                raw = stream.read(65537)
            config = decode(raw)
            validate(config, obj(version=integer(1, 1), profile=string(32), relevantMasteries=TEXTS,
                                 relevantSkills=TEXTS, namedItems=TEXTS, futureRecords=TEXTS,
                                 statWeights={"type": "object", "fields": {
                                     key: {"type": "number"} for key in config.get("statWeights", {})}}))
            if config["profile"] != "pet_cabalist" or not config["statWeights"] or len(config["statWeights"]) > 64:
                raise ProtocolError("invalid_schema")
            if any(not key or len(key) > 128 or weight <= 0 for key, weight in config["statWeights"].items()):
                raise ProtocolError("invalid_schema")
            return config, hashlib.sha256(canonical(config)).hexdigest()
        except (OSError, AttributeError, TypeError):
            raise ProtocolError("not_ready") from None

    def propose(self, data: dict) -> dict:
        config, policy_hash = self._load()
        validate(data, BUNDLE)
        for domain in ("inventory", "equipment", "character"):
            validate_domain(domain, data[domain])
        items = data["inventory"]["items"]
        all_items = items + data["equipment"]["items"] + data["storage"]["items"]
        ids = [value["itemId"] for value in all_items]
        evidence_ids = [value["itemId"] for value in data["evidence"]]
        ambiguous = len(set(ids)) != len(ids) or len(set(evidence_ids)) != len(evidence_ids)
        evidence = {value["itemId"]: value for value in data["evidence"]}
        results = []
        for value in items:
            reasons = self._protections(value, evidence.get(value["itemId"]), data, config)
            if ambiguous:
                reasons.append("ambiguous_identity")
            peers = [other for other in all_items if other["fingerprint"] == value["fingerprint"]]
            if any(self._signature(other) != self._signature(value) for other in peers):
                reasons.append("conflicting_fingerprint")
            category = "protected"
            if not reasons:
                fact = evidence[value["itemId"]]
                if fact["masteries"] or value["skillModifiers"]:
                    category, reasons = "other-build", ["other_build_modifier"]
                elif self._upgrade(value, data, evidence, config):
                    category, reasons = "upgrade", ["higher_configured_score"]
                elif self._excess(value, peers, data, evidence, config):
                    category, reasons = "sell-candidate", ["excess_exact_copy"]
                else:
                    category, reasons = "keep", ["best_or_only_copy"]
            results.append({"itemId": value["itemId"], "fingerprint": value["fingerprint"],
                            "location": dict(value["location"]), "stack": value["stack"],
                            "name": evidence.get(value["itemId"], {}).get("name", value["record"]),
                            "classification": category, "reasons": sorted(set(reasons))})
        return {"profile": config["profile"], "policyHash": policy_hash, "actionable": False, "items": results}

    @staticmethod
    def _signature(value):
        return canonical({key: child for key, child in value.items() if key not in {"itemId", "location"}})

    @staticmethod
    def _protections(value, fact, data, config):
        reasons = []
        if (not value["complete"] or not value["record"] or not value["fingerprint"] or
                not data["characterComplete"] or not data["storage"]["complete"] or
                fact is None or not fact["complete"] or not fact["name"].strip() or
                fact["fingerprint"] != value["fingerprint"]):
            reasons.append("incomplete_evidence")
        for flag in ("quest", "bound", "equipped", "locked"):
            if value["flags"][flag] is not False:
                reasons.append(flag)
        if value["flags"]["tradeable"] is not True:
            reasons.append("not_tradeable")
        if value["itemId"] in data["favorites"]:
            reasons.append("favorite")
        if value["itemType"] not in EQUIPMENT_TYPES:
            reasons.append("protected_type")
        if value["rarity"].casefold() not in {"common", "magic", "rare"}:
            reasons.append("protected_rarity")
        for field in ("component", "augment"):
            if value[field]:
                reasons.append(field + "_attached")
        if any(stat["key"] not in config["statWeights"] for stat in value["stats"]):
            reasons.append("unknown_stat")
        if any("pet" in stat["key"].casefold() for stat in value["stats"]):
            reasons.append("pet_modifier")
        if value["record"] in config["futureRecords"]:
            reasons.append("future_target")
        if fact:
            reasons.extend(fact["traits"] if set(fact["traits"]) <= TRAITS else ["unknown_trait"])
            if fact["name"].strip().casefold() in NAMED | {name.casefold() for name in config["namedItems"]}:
                reasons.append("named_item")
            if {name.casefold() for name in fact["masteries"]} & (MASTERIES | {name.casefold() for name in config["relevantMasteries"]}):
                reasons.append("relevant_mastery")
            skills = {name.casefold() for name in config["relevantSkills"]}
            skills.update(skill["record"].casefold() for skill in data["character"]["skills"])
            if any(skill["record"].casefold() in skills for skill in value["skillModifiers"]):
                reasons.append("relevant_skill")
            if fact["conversions"]:
                reasons.append("conversion")
        return reasons

    def _excess(self, value, peers, data, evidence, config):
        # Preserve a complete, unprotected equivalent. Distinct rolls are always retained.
        reliable = [peer for peer in peers if not self._protections(peer, evidence.get(peer["itemId"]), data, config)]
        stored_ids = {peer["itemId"] for peer in data["storage"]["items"]}
        if any(peer["itemId"] in stored_ids for peer in reliable):
            return True
        return len(reliable) > 1 and value["itemId"] != min(peer["itemId"] for peer in reliable)

    def _upgrade(self, value, data, evidence, config):
        peers = [peer for peer in data["equipment"]["items"] if peer["itemType"] == value["itemType"]
                 and peer["complete"] and evidence.get(peer["itemId"], {}).get("complete")
                 and evidence[peer["itemId"]]["fingerprint"] == peer["fingerprint"]
                 and all(stat["key"] in config["statWeights"] for stat in peer["stats"])]
        def score(peer):
            return sum(config["statWeights"][stat["key"]] * stat["value"] for stat in peer["stats"])
        return bool(peers) and score(value) > max(score(peer) for peer in peers)
