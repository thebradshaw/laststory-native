"""Cross-check projections against independent GLES pixels, including the ZIP path."""
import csv
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import gameplay_trace as timing
from weapon_walk import Walk

root = Path(sys.argv[1])
files = timing.read_capture(root/"visual.zip")
private = timing.read_capture(root/"timing.zip")
assert "scenes.bin" not in private and private["weapon.bin"] == files["weapon.bin"]
rows, _, _, session = timing.frames(files["frames.bin"])
assert len(rows) == 23
walk = Walk(files["weapon.bin"],session)
assert len(walk.frames)==12 and not walk.dropped and not walk.skipped
for bad in [0, 7, session+1]:
    if bad == session:
        continue
    try:
        Walk(files["weapon.bin"],bad)
        raise AssertionError("session mismatch accepted")
    except ValueError:
        pass
with (root/"review/tracks.csv").open() as fp:
    tracks = {(int(r["frame"]),r["landmark"]):r for r in csv.DictReader(fp)}
assert len(tracks)==24
scenes = files["scenes.bin"]
worst=0
for i,row in enumerate(rows):
    start=64+i*(32+320*180*4)
    seq,pid,_,flags,_=timing.SCENE.unpack_from(scenes,start)
    mid = row["kind"]=="middle"
    assert seq==i+1 and pid==row["id"] and mid==bool(flags&1)
    red=scenes[start+32:start+32+320*180*4:4]
    for name,colour,upper in [("blade",192,True),("hilt",96,False)]:
        # A bilinear edge on the brighter rectangle can also equal 96.
        group=[(j%320+.5,j//320+.5) for j,v in enumerate(red)
               if v==colour and (j//320<90)==upper]
        assert group
        data=tracks[row["gameFrame"],name]
        assert int(data["pose_verified"])==int(i>0)
        for axis,letter in enumerate("xy"):
            centre=sum(point[axis] for point in group)/len(group)
            key=("middle" if mid else "xy")+"_"+letter
            worst=max(worst,abs(centre-float(data[key])))
            if mid:
                assert abs(float(data["baseline_"+letter])-float(data[key])) < .001
assert worst<=.51, worst
print(f"PASS 46 landmark positions on 23 captured pictures, peak axis error {worst:.3f} thumbnail px")

from weapon_walk import restore_anchors, check_candidate, reversal
assert reversal(None, (1,0), (2,0)) is None
assert reversal((0,0), (1,0), (2,0)) == 0
assert reversal((0,0), (1,0), (1,0)) == 0
assert reversal((0,0), (2,0), (1,0)) == 1
assert reversal((0,0), (1,1), (2,0)) == 0
pins=root/"review/landmarks.json"
assert set(restore_anchors(pins,walk))=={"blade","hilt"}
other=bytearray(files["weapon.bin"])
other[2000] ^= 1
try:
    restore_anchors(pins,Walk(other, session))
    raise AssertionError("accepted a different recording")
except ValueError as error:
    assert "different capture" in str(error)
fixture=[dict(landmark=label,frame=4,baseline_excursion=0.,middle_excursion=0.,candidate_excursion=.5)
         for label in ("blade","hilt")]
try:
    check_candidate(fixture,.1)
    raise AssertionError("failed to detect overshoot")
except ValueError as error:
    assert "increased" in str(error)
