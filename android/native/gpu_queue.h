#pragma once
#include <GLES3/gl32.h>
#include <cstdint>

// Render thread only. Insert a marker after each real frame's rendering,
// including any intermediate image, before the display swap. At the next
// boundary, sample the queue without requesting a flush or waiting for it.
// Driver buffering can affect this measure. It is neither a GPU timer nor
// a count of missed display refreshes.
class TlsGpuQueue {
public:
    struct Stats {
        uint64_t polls = 0;     // boundaries with a usable previous marker
        uint64_t late = 0;      // previous frame's marker still unsignalled
        uint64_t peak = 0;      // pending prior frames, capped at four
        uint64_t failures = 0;  // marker creation or polling errors
    };

    TlsGpuQueue() = default;
    TlsGpuQueue(const TlsGpuQueue&) = delete;
    TlsGpuQueue& operator=(const TlsGpuQueue&) = delete;

    void completed_frame() {
        if (count) sample();
        // Keep the newest four markers during sustained overload. Deleting
        // an unsignalled sync does not wait for the associated GPU work.
        if (count == capacity) pop();
        const GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (!sync) {
            ++stats.failures;
            // Without a new marker the next frame has no reliable baseline.
            shutdown();
            return;
        }
        markers[(first + count) % capacity] = sync;
        ++count;
    }

    // The renderer owns the ordered queue. A timeout on the second
    // newest marker means at least two prior game frames are unfinished.
    // Never flush, wait, or infer overload from an error.
    bool two_pending() const {
        if (count < 2) return false;
        const auto prior = markers[(first + count - 2) % capacity];
        return glClientWaitSync(prior, 0, 0) == GL_TIMEOUT_EXPIRED;
    }

    Stats take() {
        const Stats result = stats;
        stats = {};
        return result;
    }

    // Call while the creating GL context is current. No GL work in a
    // destructor, which may run after SDL has destroyed the context.
    void shutdown() {
        while (count) pop();
        first = 0;
    }

private:
    static constexpr unsigned capacity = 4;
    GLsync markers[capacity]{};
    unsigned first = 0, count = 0;
    Stats stats{};

    void pop() {
        glDeleteSync(markers[first]);
        first = (first + 1) % capacity;
        --count;
    }

    void sample() {
        while (count) {
            const GLenum result = glClientWaitSync(markers[first], 0, 0);
            if (result == GL_TIMEOUT_EXPIRED) {
                // All markers belong to the same ordered command stream.
                ++stats.late;
                if (count > stats.peak) stats.peak = count;
                break;
            }
            if (result != GL_ALREADY_SIGNALED && result != GL_CONDITION_SATISFIED) {
                ++stats.failures;
                shutdown();
                return;
            }
            pop();
        }
        ++stats.polls;
    }
};
