"""Pick and follow diagnostic landmarks in one TLS weapon capture.

Each part contains owner, view, mesh and tag, plus up to six projected local
extrema in xy. Other fields can project those same extrema for the middle
picture or a candidate renderer. Each projected field may have a parallel
list named <field>_depth containing positive clip w (-eye.z). Use None for
unavailable points. Omit the depth lists for orthographic input.

choose returns candidates, never an automatic assertion of weapon identity.
A segment between extrema approximates a landmark on a long object. It may
lie inside the object, cross empty space or be occluded. Select the right
candidate against the reference picture, then pass the original hit to
follow for each picture. Blade and grip can share a part with different t.
"""

from itertools import combinations
from math import hypot, isfinite


def _point(part, field, i):
    xy = part.get(field)
    if not xy or i < 0 or i >= len(xy) or xy[i] is None:
        return None
    x, y = xy[i]
    depths = part.get(field + "_depth")
    if depths is not None and i >= len(depths):
        return None
    w = 1.0 if depths is None else depths[i]
    if (w is None or w <= 0 or not isfinite(w) or
            not isfinite(x) or not isfinite(y)):
        return None
    return x, y, w


def choose(parts, x, y):
    """Rank one hit per projected part by screenshot distance in pixels.

    Tie-break in favour of the longest projected segment. Retain overlapping
    parts, even if their projected anchors coincide. The caller decides
    whether any candidate is sufficiently close for a meaningful lock.
    """
    if not isfinite(x) or not isfinite(y):
        return []
    hits = []
    for part in parts:
        points = [(i, p) for i in range(6) if (p := _point(part, "xy", i))]
        if not points:
            continue
        if len(points) == 1:
            points.append(points[0])
        best = None
        for (a, (ax, ay, aw)), (b, (bx, by, bw)) in combinations(points, 2):
            dx, dy = bx - ax, by - ay
            size = dx * dx + dy * dy
            if not isfinite(size):
                continue
            s = ((x - ax) * dx + (y - ay) * dy) / size if size else 0.0
            s = min(1.0, max(0.0, s))
            distance = hypot((x - ax) - s * dx, (y - ay) - s * dy)
            if not isfinite(distance):
                continue
            # Invert perspective division. Store a fraction in local 3D
            # space so a turn towards the camera preserves the landmark.
            t = s * aw / ((1.0 - s) * bw + s * aw)
            candidate = distance, -size, a, b, t
            if best is None or candidate < best:
                best = candidate
        if best is not None:
            distance, length_key, a, b, t = best
            hits.append(((distance, length_key), dict(part=part, a=a, b=b, t=t, distance=distance)))
    hits.sort(key=lambda item: item[0])
    return [hit for _, hit in hits]


def follow(hit, parts):
    """Return the identified part in another picture, or None for a gap.

    A palette slot or draw number can change, so neither resolves an
    ambiguity. A matching material can separate repeated passes. Renaming
    is allowed only for an owned rigid piece with a unique matching mesh.
    An unowned part needs a nonzero tag that still matches exactly.
    """
    ref = hit["part"]
    owner, view, mesh, tag = (ref[k] for k in ("owner", "view", "mesh", "tag"))
    if not mesh or not (owner or tag):
        return None
    same = [p for p in parts if p["owner"] == owner and
            p["view"] == view and p["mesh"] == mesh]
    exact = [p for p in same if p["tag"] == tag]
    if len(exact) == 1:
        return exact[0]
    if exact and ref.get("material"):
        passes = [p for p in exact if p.get("material") == ref["material"]]
        if len(passes) == 1:
            return passes[0]
    if owner and tag & 3 == 2 and len(same) == 1 and same[0]["tag"] & 3 == 2:
        return same[0]
    return None


def locate(hit, part, field="xy"):
    """Project the picked local fraction into another picture or pose."""
    if part is None:
        return None
    t = hit["t"]
    if not 0 <= t <= 1:
        return None
    a = _point(part, field, hit["a"])
    b = _point(part, field, hit["b"])
    if t == 0 and a:
        return a[:2]
    if t == 1 and b:
        return b[:2]
    if a is None or b is None:
        return None
    s = t * b[2] / ((1.0 - t) * a[2] + t * b[2])
    return (1.0 - s) * a[0] + s * b[0], (1.0 - s) * a[1] + s * b[1]
