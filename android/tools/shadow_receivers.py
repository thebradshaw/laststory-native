"""Read the optional SRX1 uint32_t section from one shadow capture frame.

Call decode(section_bytes) on exactly 4 * shadow_receiver_count() bytes.
The standalone command reads one section per file, not the outer capture.
"""
import json
import math
from pathlib import Path
from struct import unpack
import sys


def decode(raw: bytes) -> dict:
    result = {"passes": [], "receivers": [], "omitted_passes": 0, "omitted_draws": 0}
    if not raw:
        return result
    if len(raw) < 32 or len(raw) > 16384 or len(raw) % 4 or raw[:4] != b"SRX1":
        raise ValueError("Invalid SRX1 header")
    words = unpack(f"<{len(raw)//4}I", raw)
    # Unused GX rows can contain NaNs. Keep the rest of the recording
    # decodable, using JSON null for individual non-finite floats.
    floats = tuple(x if math.isfinite(x) else None for x in unpack(f"<{len(words)}f", raw))
    npass, nrecv = words[1:3]
    if npass > 22 or nrecv > 28 or 8 + 32*npass + 120*nrecv != len(words):
        raise ValueError("Invalid SRX1 counts")
    result["omitted_passes"], result["omitted_draws"] = words[3:5]

    def lens(k):
        return {"parameters": floats[k:k+6], "orthographic": bool(words[k+6])}

    def pose(k):
        return {"viewport": floats[k:k+4], "projection": lens(k+4),
                "position": floats[k+11:k+23], "texture": floats[k+23:k+35],
                "post": floats[k+35:k+47]}

    i = 8
    while i < len(words):
        if words[i] == 1 and npass:
            p = words[i:i+32]
            item = {"pass": p[1], "dest": p[2], "first_draw": p[3], "end_draw": p[4],
                    "flags": p[5], "crop": (p[6]&1023, (p[6]>>10)&1023,
                                             (p[7]&1023)+1, ((p[7]>>10)&1023)+1),
                    "copy_control": p[8], "pixel_control": p[9],
                    "half_size": bool(p[8]&512), "scale": floats[i+10],
                    "input_count": p[11], "inputs": p[12:12+min(4,p[11])],
                    "mixed_projection_or_viewport": bool(p[5]&2)}
            if p[5]&1:
                item.update(first_caster_draw=p[16], viewport=floats[i+17:i+21],
                            projection=lens(i+21), scissor=p[28:32])
            result["passes"].append(item)
            npass -= 1
            i += 32
        elif words[i] == 2 and nrecv:
            p = words[i:i+120]
            item = {"draw": p[1], "view": p[2], "pass": p[3], "dest": p[4],
                    "map": p[5], "coord": p[6], "stage": p[7], "flags": p[8],
                    "vertices": p[9], "position_row": p[10], "texture_row": p[11],
                    "position_tag": p[12], "texture_tag": p[13],
                    "texgen": p[14], "source": (p[14]>>7)&31,
                    "post_control": p[15], "post_row": p[15]&63,
                    "dual": bool(p[8]&1), "position_rows": p[16] | (p[17]<<32),
                    "position_owner": p[18], "texgen_count": p[19],
                    "texture_owner": p[20], "scale": floats[i+21],
                    "real": pose(i+26), "mid": None}
            if p[8]&16:
                binding = ("texture" if not p[8]&128 else
                           "replay" if p[8]&32 else "start" if p[8]&64 else "real")
                item["mid"] = dict(pose(i+73), dest=p[22], view=p[23],
                                   position_row=p[24]&255, texture_row=(p[24]>>8)&255,
                                   binding=binding, private_rewrite=bool(p[8]&256),
                                   view_valid=bool(p[8]&512))
            result["receivers"].append(item)
            nrecv -= 1
            i += 120
        else:
            raise ValueError(f"Unexpected SRX1 record at word {i}")
    return result


if __name__ == "__main__":
    for filename in sys.argv[1:]:
        print(json.dumps(decode(Path(filename).read_bytes())))
