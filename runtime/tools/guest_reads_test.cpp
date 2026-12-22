// SPDX-License-Identifier: MPL-2.0
// (this fork, Dec 21 2026) runtime/src/guest_reads.h: a search through guest memory while files are read into it. As on
// the Switch, the pages of a read can't be touched until it is done (here with mprotect); one touch ends the test.
//   g++ -std=c++20 -O2 -pthread -I runtime/src runtime/tools/guest_reads_test.cpp -o guest_reads_test && ./guest_reads_test
// "./guest_reads_test plain" searches without the guard, as the build of Dec 21 did: it must end in a crash.
#include "guest_reads.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <sys/mman.h>
#include <thread>

static int failed = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); failed++; } } while (0)

int main(int argc, char** argv) {
    const bool plain = argc > 1 && std::string(argv[1]) == "plain";
    constexpr uint32_t kSize = 64u << 20, kFrom = 1u << 20;
    uint8_t* m = static_cast<uint8_t*>(mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    uint8_t head[64];
    for (int i = 0; i < 64; i++) head[i] = uint8_t(i ? i * 7 : 'F');
    auto find = [&] { return guest_reads::find(m, kFrom, kSize, 0x100, head, 64); };

    // places: nothing, the first, the last that fits, not on the step, two of them
    CHECK(find() == 0);
    memcpy(m + kSize - 0x100, head, 64);
    CHECK(find() == kSize - 0x100);
    memcpy(m + kFrom + 0x80, head, 64);
    CHECK(find() == kSize - 0x100);
    memcpy(m + kFrom, head, 64);
    CHECK(find() == kFrom);
    memset(m + kFrom, 0, 0x1000);
    {   // being read: not there; read: there again. Its neighbours stay visible
        const guest_reads::Reading r(kSize - 0x100, 0x100);
        CHECK(find() == 0);
        CHECK(!guest_reads::same(m, kSize - 0x100, head, 64));
        CHECK(guest_reads::same(m, kSize - 0x2000, m + kSize - 0x2000, 64));
    }
    CHECK(find() == kSize - 0x100);
    CHECK(guest_reads::same(m, kSize - 0x100, head, 64));
    CHECK(guest_reads::g_active.empty());

    // three threads read files of 4 KiB to 2 MiB all over, two search
    std::atomic<bool> stop{false};
    std::atomic<int> reads{0}, searches{0}, right{0};
    std::atomic<long> longest{0};
    std::vector<std::thread> t;
    for (int k = 0; k < 3; k++)
        t.emplace_back([&, k] {
            std::mt19937 rng(k + 1);
            const uint32_t lane = kFrom + uint32_t(k) * 0x1400000;
            while (!stop) {
                const uint32_t size = 0x1000u * (1 + rng() % 512), at = lane + 0x1000u * (rng() % ((0x1400000 - size) / 0x1000));
                const auto a = std::chrono::steady_clock::now();
                const guest_reads::Reading r(at, size);
                const long us = long(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - a).count());
                long was = longest.load();
                while (us > was && !longest.compare_exchange_weak(was, us)) {}
                mprotect(m + at, size, PROT_NONE);
                std::this_thread::sleep_for(std::chrono::microseconds(200 + rng() % 800));
                mprotect(m + at, size, PROT_READ | PROT_WRITE);
                m[at] = uint8_t(rng());
                reads++;
            }
        });
    for (int k = 0; k < 2; k++)
        t.emplace_back([&] {
            while (!stop) {
                uint32_t at = 0;
                if (!plain) at = find();
                else
                    for (uint32_t a = kFrom; a + 64 <= kSize && !at; a += 0x100)
                        if (m[a] == 'F' && !memcmp(m + a, head, 64)) at = a;
                searches++, right += at == kSize - 0x100;
            }
        });
    std::this_thread::sleep_for(std::chrono::seconds(5));
    stop = true;
    for (auto& x : t) x.join();
    CHECK(reads > 100 && searches > 10 && right == searches);
    CHECK(guest_reads::g_active.empty());
    printf("guest_reads_test: %d reads, %d searches, all right %d, longest wait of a read %ld us, %d failed\n", reads.load(), searches.load(),
           right == searches, longest.load(), failed);
    return failed ? 1 : 0;
}
