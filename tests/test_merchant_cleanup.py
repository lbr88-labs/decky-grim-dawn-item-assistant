import sys
import unittest
from pathlib import Path
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from merchant_cleanup import classify, shop


class MerchantRules(unittest.TestCase):
    def setUp(self):
        self.item = dict(record="records/items/gearhead/test.dbr", stack=1, prefix="", suffix="", component="", augment="")
        self.profile = dict(reserveRecords=[], masteryPaths=["/playerclass08/"], allocation={"skillRecords":set(), "summons":{"summon_record"}})
        self.data = {self.item["record"]: dict(Class="ArmorProtective_Head", itemClassification="Common", defensiveProtection=20),
                     "worn": dict(Class="ArmorProtective_Head", defensiveProtection=100)}
        self.db = Mock()

    def decide(self):
        return classify(self.item, [["worn"]], self.profile, self.data.get, self.db)

    def test_plain_inferior_armor(self):
        self.assertEqual(self.decide(), "sell")

    def test_build_bonuses_on_affixes(self):
        self.item["suffix"] = "suffix"
        self.data["suffix"] = dict(petBonusName="pet")
        self.assertEqual(self.decide(), "build_review")

    def test_component_and_reserve(self):
        self.profile["reserveRecords"].append(self.item["record"])
        self.assertEqual(self.decide(), "keep")
        self.profile["reserveRecords"].clear()
        self.item["component"] = "fur"
        self.assertEqual(self.decide(), "keep")

    def test_merchant_nearby_but_trade_unconfirmed(self):
        bridge = Mock()
        bridge.invoke.side_effect = [dict(open=False), []]
        self.assertIsNone(shop(bridge))
        self.assertEqual(bridge.invoke.call_count, 2)
