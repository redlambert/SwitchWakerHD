// SPDX-License-Identifier: MPL-2.0
// (this fork, Dec 21 2026) The parts of the game's memory a file is being read into, and searches that keep out of them.
//
// On the Switch the kernel takes a read's destination pages away from the program until the read is done: any other
// thread that only looks at them meanwhile ends in a data abort. The game itself never does; a search through all of its
// memory for a file (Link.bfres) can. Every host read into guest memory is bracketed by Reading, and searches go
// through find(), which leaves the pages being read alone. No game or renderer header, so it is tested on its own
// (runtime/tools/guest_reads_test.cpp).
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace guest_reads {
struct Range { uint64_t from, to; };  // whole 4 KiB pages, guest addresses
inline std::mutex g_mutex;
inline std::vector<Range> g_active;

inline Range pages(uint64_t at, uint64_t size) { return {at & ~0xFFFull, (at + size + 0xFFF) & ~0xFFFull}; }

// around a read of `size` bytes into guest address `at`, on the thread that reads
class Reading {
public:
    Reading(uint32_t at, uint64_t size) : range_(pages(at, size)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_active.push_back(range_);
    }
    ~Reading() {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = std::find_if(g_active.begin(), g_active.end(), [&](const Range& r) { return r.from == range_.from && r.to == range_.to; });
        if (it != g_active.end()) g_active.erase(it);
    }
    Reading(const Reading&) = delete;
    Reading& operator=(const Reading&) = delete;

private:
    Range range_;
};

// (g_mutex held) whether a read is going on in [at, at + size)
inline bool busy(uint64_t at, uint64_t size) {
    return std::any_of(g_active.begin(), g_active.end(), [&](const Range& r) { return at < r.to && r.from < at + size; });
}

// whether guest memory at `at` holds these bytes (false while a file is being read there)
inline bool same(const uint8_t* memory, uint32_t at, const uint8_t* bytes, size_t size) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return !busy(at, size) && memcmp(memory + at, bytes, size) == 0;
}

// The first place in [from, to) on a `step` boundary that holds these bytes, 0 when there is none. `memory` is guest
// address 0. The lock is held for one page at a time, so a read waits a few microseconds at most.
inline uint32_t find(const uint8_t* memory, uint32_t from, uint32_t to, uint32_t step, const uint8_t* bytes, size_t size) {
    if (!size || !step || to < from || to - from < size) return 0;
    const uint64_t last = uint64_t(to) - size;
    for (uint64_t at = from; at <= last;) {
        const uint64_t page_end = std::min<uint64_t>((at | 0xFFF) + 1, last + 1);
        std::lock_guard<std::mutex> lock(g_mutex);
        for (; at < page_end; at += step) {
            if (!g_active.empty() && busy(at, size)) continue;
            const uint8_t* p = memory + at;
            if (p[0] == bytes[0] && memcmp(p, bytes, size) == 0) return uint32_t(at);
        }
    }
    return 0;
}
}  // namespace guest_reads
