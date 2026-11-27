import copy
import json
from pathlib import Path
import random
import tempfile
import unittest
import uuid

from backend.integration_protocol import ProtocolError


def item(number=1):
    return {"itemId": str(uuid.UUID(int=number)), "fingerprint": "exact-copy", "record": "records/ordinary.dbr",
            "prefix": "", "suffix": "", "component": "", "augment": "",
            "location": {"container": "bag", "slot": number, "x": 0, "y": 0}, "stack": 1,
            "rarity": "common", "itemType": "armor", "complete": True,
            "flags": {"quest": False, "bound": False, "equipped": False, "locked": False, "tradeable": True},
            "stats": [{"key": "armor", "value": 10, "display": "10 armor"}], "skillModifiers": []}


def evidence(value):
    return {"itemId": value["itemId"], "fingerprint": value["fingerprint"], "name": "Ordinary armor",
            "complete": True, "traits": [], "masteries": [], "conversions": []}


def bundle():
    current, stored = item(), item(2)
    return {"inventory": {"items": [current]}, "equipment": {"items": []}, "storage": {"complete": True, "items": [stored]},
            "character": {"name": "Fixture", "level": 50, "stats": [], "skills": []},
            "evidence": [evidence(current), evidence(stored)], "favorites": [], "characterComplete": True}


class PolicyTests(unittest.TestCase):
    def setUp(self):
        from backend.policy import PolicyEngine
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.path = Path(self.temporary.name) / "policy.json"
        self.config = {"version": 1, "profile": "pet_cabalist", "relevantMasteries": ["occultist", "necromancer"],
                       "relevantSkills": ["raise skeletons"], "namedItems": ["Salt Bag", "Marrow Band", "Mark of Broken Oaths"],
                       "futureRecords": [], "statWeights": {"armor": 1}}
        self.write()
        self.engine = PolicyEngine(self.path)

    def write(self):
        self.path.write_text(json.dumps(self.config))

    def proposal(self, data=None):
        return self.engine.propose(data or bundle())["items"][0]

    def test_golden_ordinary_exact_excess_copy_is_only_a_proposal(self):
        data = bundle()
        before = copy.deepcopy(data)
        result = self.proposal(data)
        self.assertEqual(result["classification"], "sell-candidate")
        self.assertEqual(result["reasons"], ["excess_exact_copy"])
        self.assertEqual(result["fingerprint"], "exact-copy")
        self.assertEqual(data, before)
        self.assertFalse(self.engine.propose(data)["actionable"])

    def test_every_hard_protection_wins_over_duplicate(self):
        cases = []
        for flag in ("quest", "bound", "equipped", "locked"):
            cases.append((flag, lambda d, f=flag: d["inventory"]["items"][0]["flags"].update({f: True})))
        cases += [(kind, lambda d, k=kind: d["inventory"]["items"][0].update(itemType=k)) for kind in
                  ("material", "component", "blueprint", "note", "augment", "consumable", "key", "currency")]
        cases += [(rarity, lambda d, r=rarity: d["inventory"]["items"][0].update(rarity=r)) for rarity in ("epic", "legendary", "unknown")]
        cases += [(trait, lambda d, t=trait: d["evidence"][0]["traits"].append(t)) for trait in
                  ("set", "monster_infrequent", "double_rare", "ascendant", "pet")]
        cases += [("favorite", lambda d: d["favorites"].append(d["inventory"]["items"][0]["itemId"])),
                  ("component_attached", lambda d: d["inventory"]["items"][0].update(component="component.dbr")),
                  ("augment_attached", lambda d: d["inventory"]["items"][0].update(augment="augment.dbr"))]
        for name, change in cases:
            with self.subTest(name=name):
                data = bundle(); change(data)
                self.assertEqual(self.proposal(data)["classification"], "protected")

    def test_named_items_masteries_skills_conversions_and_future_targets(self):
        for name in self.config["namedItems"]:
            data = bundle(); data["evidence"][0]["name"] = name.swapcase()
            self.assertIn("named_item", self.proposal(data)["reasons"])
        for mastery in ("occultist", "necromancer"):
            data = bundle(); data["evidence"][0]["masteries"] = [mastery]
            self.assertIn("relevant_mastery", self.proposal(data)["reasons"])
        data = bundle(); data["inventory"]["items"][0]["skillModifiers"] = [{"record": "raise skeletons", "level": 1, "modifier": "+1"}]
        self.assertIn("relevant_skill", self.proposal(data)["reasons"])
        data = bundle(); data["evidence"][0]["conversions"] = [{"skill": "raise skeletons", "from": "physical", "to": "vitality"}]
        self.assertIn("conversion", self.proposal(data)["reasons"])
        self.config["futureRecords"] = ["records/ordinary.dbr"]; self.write()
        self.assertIn("future_target", self.proposal()["reasons"])

    def test_incomplete_unknown_or_unbound_evidence_is_protected(self):
        changes = [lambda d: d["inventory"]["items"][0].update(complete=False),
                   lambda d: d["inventory"]["items"][0]["flags"].update(quest=None),
                   lambda d: d["inventory"]["items"][0]["flags"].update(tradeable=False),
                   lambda d: d["evidence"][0].update(complete=False), lambda d: d.update(evidence=[]),
                   lambda d: d["evidence"][0].update(fingerprint="different"),
                   lambda d: d["storage"].update(complete=False), lambda d: d.update(characterComplete=False),
                   lambda d: d["inventory"]["items"][0].update(record=""),
                   lambda d: d["inventory"]["items"][0]["stats"][0].update(key="unknown_stat")]
        for change in changes:
            data = bundle(); change(data)
            self.assertEqual(self.proposal(data)["classification"], "protected")

    def test_duplicate_identity_and_conflicting_fingerprint_fail_closed(self):
        for location in ("inventory", "storage"):
            data = bundle(); data[location]["items"].append(copy.deepcopy(data["inventory"]["items"][0]))
            self.assertEqual(self.proposal(data)["classification"], "protected")
        data = bundle(); data["storage"]["items"][0]["stats"][0]["value"] = 999
        self.assertEqual(self.proposal(data)["classification"], "protected")

    def test_blank_evidence_names_protect_inventory_and_cannot_prove_a_retained_copy(self):
        for name in ("", " ", "\t\n", "\u2003"):
            with self.subTest(name=repr(name)):
                data = bundle()
                for fact in data["evidence"]:
                    fact["name"] = name
                before = copy.deepcopy(data)
                result = self.proposal(data)
                self.assertEqual(result["classification"], "protected")
                self.assertIn("incomplete_evidence", result["reasons"])
                self.assertEqual(data, before)
                # A named inventory copy still cannot rely on unnamed storage evidence.
                data["evidence"][0]["name"] = "Ordinary armor"
                self.assertEqual(self.proposal(data)["classification"], "keep")

    def test_only_or_best_copy_is_kept_and_bag_duplicates_keep_one(self):
        data = bundle(); data["storage"]["items"] = []; data["evidence"] = data["evidence"][:1]
        self.assertEqual(self.proposal(data)["classification"], "keep")
        data["inventory"]["items"].append(item(2)); data["evidence"].append(evidence(item(2)))
        results = self.engine.propose(data)["items"]
        self.assertEqual([r["classification"] for r in results], ["keep", "sell-candidate"])

    def test_upgrade_and_other_build_are_kept_with_reasons(self):
        data = bundle(); data["equipment"]["items"] = [item(3)]
        data["equipment"]["items"][0]["stats"][0]["value"] = 5
        data["equipment"]["items"][0]["fingerprint"] = "weaker"
        data["evidence"].append(evidence(data["equipment"]["items"][0]))
        self.assertEqual(self.proposal(data)["classification"], "upgrade")
        data = bundle(); data["evidence"][0]["masteries"] = ["soldier"]
        self.assertEqual(self.proposal(data)["classification"], "other-build")

    def test_hot_reload_changes_proposal_without_hook_or_engine_restart(self):
        before = self.engine.propose(bundle())
        self.config["futureRecords"] = ["records/ordinary.dbr"]; self.write()
        after = self.engine.propose(bundle())
        self.assertNotEqual(before["policyHash"], after["policyHash"])
        self.assertEqual(after["items"][0]["classification"], "protected")
        self.path.write_text('{"version":1,"version":1}')
        with self.assertRaises(ProtocolError):
            self.engine.propose(bundle())

    def test_deterministic_fuzz_never_sells_any_protected_or_unknown_item(self):
        randomizer = random.Random(42)
        for _ in range(200):
            data = bundle(); value = data["inventory"]["items"][0]
            value["flags"][randomizer.choice(["quest", "bound", "equipped", "locked"])] = randomizer.choice([True, None])
            value["stats"][0]["value"] = randomizer.randint(-100, 100)
            self.assertEqual(self.proposal(data)["classification"], "protected")

    def test_malformed_inputs_and_policy_cannot_remove_hard_guards(self):
        data = bundle(); data["evidence"][0]["traits"] = ["new_unrecognized_trait"]
        self.assertEqual(self.proposal(data)["classification"], "protected")
        data = bundle(); data["evidence"][0]["name"] = "Salt Bag"
        self.config["namedItems"] = []; self.write()
        self.assertEqual(self.proposal(data)["classification"], "protected")
        data = bundle(); data["inventory"]["items"][0]["stats"][0]["key"] = "petDamage"
        self.config["statWeights"]["petDamage"] = 1; self.write()
        self.assertIn("pet_modifier", self.proposal(data)["reasons"])
        for mutate in (lambda d: d.update(extra=True), lambda d: d["inventory"]["items"][0].update(stack=True),
                       lambda d: d["evidence"][0].update(itemId="0x1234")):
            data = bundle(); mutate(data)
            with self.assertRaises(ProtocolError):
                self.engine.propose(data)


class PolicyEndpointTests(unittest.TestCase):
    def test_controller_proposal_uses_only_explicit_evidence_provider(self):
        from backend.controller import GdiaController
        from backend.policy import PolicyEngine
        from .helpers import make_paths
        with tempfile.TemporaryDirectory() as temporary:
            controller = GdiaController(paths=make_paths(Path(temporary)),
                                        policy=PolicyEngine(Path(__file__).resolve().parents[1] / "policy/pet-cabalist.json"),
                                        proposal_source=bundle)
            self.assertEqual(controller.policy_proposal()["items"][0]["classification"], "sell-candidate")
            unavailable = GdiaController(paths=make_paths(Path(temporary)))
            with self.assertRaises(ProtocolError) as caught:
                unavailable.policy_proposal()
            self.assertEqual(caught.exception.code, "not_ready")

