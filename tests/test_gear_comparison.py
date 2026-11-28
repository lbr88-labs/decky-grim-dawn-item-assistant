import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from gear_comparison import compare


class ComparisonTests(unittest.TestCase):
    def test_two_handed_change_includes_lost_offhand_and_caps_skill(self):
        a = 'records/items/gearweapons/guns2h/new'
        b = 'records/items/gearweapons/axes1h/old'
        c = 'records/items/gearweapons/focus/old'
        lookup = {a: {'augmentSkillName1':'skill', 'augmentSkillLevel1':3},
                  'skill': {'skillDisplayName':'skeleton'},
                  b: {'characterRunSpeedModifier':4},
                  c: {'petBonusName':'pet'}, 'pet':{'petoffensiveTotalDamageModifier':30}}.get
        item = dict(record=a, prefix='', suffix='', component='', augment='')
        ranks = {'skeleton': dict(level=14,bonus=12,effective=26,cap=26)}
        result, = compare(item, [[b],[c]], lookup, ranks)
        self.assertEqual(result['skillRanks']['skeleton']['excessAfter'],3)
        self.assertEqual(result['databaseDeltas']['characterRunSpeedModifier'],-4)
        self.assertEqual(result['databaseDeltas']['petoffensiveTotalDamageModifier'],-30)
