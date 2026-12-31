"""Landmark regression cases for the host attachment tracker."""
import importlib.util
import math
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    "weapon_track", Path(__file__).resolve().parents[1] / "tools/weapon_track.py")
track = importlib.util.module_from_spec(spec)
spec.loader.exec_module(track)


def part(**updates):
    p = dict(owner=37, tag=12, mesh=22, view=1, row=0, material=19, draw=114,
             xy=[(10., 20.), (90., 20.), (30., 20.), (75., 20.), None, None])
    p.update(updates)
    return p


class WeaponTrackTests(unittest.TestCase):
    def test_hits_preserve_overlapping_parts(self):
        blade, copy = part(), part(owner=9)
        near = part(xy=[(30, 42), (50, 42)])
        hits = track.choose([near, blade, copy], 30, 21)
        self.assertEqual([h["part"] for h in hits], [blade, copy, near])
        self.assertEqual([h["distance"] for h in hits], [1, 1, 21])
        self.assertEqual((hits[0]["a"], hits[0]["b"], hits[0]["t"]), (0, 1, .25))
        self.assertEqual(track.locate(hits[0], blade), (30., 20.))

    def test_two_landmarks_on_same_piece(self):
        blade = part()
        tip = track.choose([blade], 95, 20)[0]
        grip = track.choose([blade], 10, 20)[0]
        self.assertEqual(tip["distance"], 5.)
        self.assertEqual(grip["distance"], 0.)
        moved = part(xy=[(40., 40.), (40., 120.)])
        self.assertEqual(track.locate(tip, moved), (40., 120.))
        self.assertEqual(track.locate(grip, moved), (40., 40.))

    def test_perspective_turn_keeps_local_fraction(self):
        # The 3D midpoint projects to 3/4 of the screen segment when its
        # endpoints are at depths 1 and 3. Flipping the object reverses it.
        blade = part(xy=[(20., 10.), (100., 10.)], xy_depth=[1., 3.])
        hit = track.choose([blade], 80, 11)[0]
        self.assertAlmostEqual(hit["t"], .5)
        self.assertEqual(track.locate(hit, blade), (80., 10.))
        moved = part(xy=[(30., 20.), (30., 100.)], xy_depth=[3., 1.],
                     mid=[(20., 20.), (60., 60.)], mid_depth=[2., 2.])
        self.assertEqual(track.locate(hit, moved), (30., 40.))
        self.assertEqual(track.locate(hit, moved, "mid"), (40., 40.))
        self.assertIsNone(track.locate(hit, moved, "missing"))

    def test_clipped_or_collapsed(self):
        missing = part(xy=[None] * 6)
        behind = part(xy_depth=[-1, 0, math.nan, None, 2, 2])
        self.assertEqual(track.choose([missing, behind], 10, 20), [])
        self.assertEqual(track.choose([part()], math.inf, 20), [])
        for p in (part(xy=[None, (7, 6)]), part(xy=[(7, 6)] * 6)):
            hit = track.choose([p], 10, 10)[0]
            self.assertEqual(hit["distance"], 5.)
            self.assertEqual(track.locate(hit, p), (7., 6.))
        middle = track.choose([part()], 50, 20)[0]
        tip = track.choose([part()], 90, 20)[0]
        partial = part(xy=[None, (3, 1)])
        self.assertIsNone(track.locate(middle, partial))
        self.assertIsNone(track.locate(middle, None))
        self.assertEqual(track.locate(tip, partial), (3, 1))

    def test_reordering_and_loss(self):
        hit = track.choose([part()], 62, 20)[0]
        moved = part(draw=3, row=12)
        wrong = [part(owner=5), part(view=2), part(mesh=9), part(tag=16)]
        self.assertIs(track.follow(hit, wrong + [moved]), moved)
        self.assertIsNone(track.follow(hit, wrong))
        self.assertIsNone(track.follow(hit, []))
        self.assertIs(track.follow(hit, [moved] + wrong), moved)

    def test_repeated_geometry_with_conflicting_passes(self):
        hit = track.choose([part()], 62, 20)[0]
        moved = part(draw=3, row=12)
        self.assertIsNone(track.follow(hit, [moved, part()]))
        self.assertIsNone(track.follow(hit, [part(material=10), part(material=11)]))
        self.assertIs(track.follow(hit, [part(material=10), moved]), moved)

    def test_rigid_rename_requires_unique_owned_mesh(self):
        hit = track.choose([part(tag=6)], 62, 20)[0]
        new = part(tag=10, row=3, draw=57)
        self.assertIs(track.follow(hit, [new]), new)
        self.assertIsNone(track.follow(hit, [part(tag=12)]))
        self.assertIsNone(track.follow(hit, [part(tag=14), new]))
        self.assertIsNone(track.follow(hit, [part(tag=14, owner=44)]))
        no_owner = track.choose([part(owner=0, tag=6)], 62, 20)[0]
        self.assertIsNone(track.follow(no_owner, [part(owner=0, tag=10)]))
        self.assertIsNotNone(track.follow(no_owner, [part(owner=0, tag=6)]))
        neither = part(owner=0, tag=0)
        self.assertIsNone(track.follow(track.choose([neither], 62, 20)[0], [neither]))


if __name__ == "__main__":
    unittest.main()
