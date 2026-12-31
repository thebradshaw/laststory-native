#pragma once

// Full queue, one new picture to insert. Preserve real frames for a single
// miss. For consecutive misses, move past an old real picture instead of
// stripping every midpoint out of the recovery sequence.
template<class Queue>
unsigned tls_evict(const Queue& waiting, bool recovering) {
    if (!recovering) {
        for (unsigned i = 0; i < waiting.size(); ++i)
            if (waiting[i].mid) return i;
    }
    return 0;
}
