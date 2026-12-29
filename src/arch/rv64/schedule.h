// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "support/containers.h"

#include <bit>

namespace Ftl::RV64 {

// Puts the instructions of a stretch without jumps into the order in which a core with two instructions per cycle can start them.
// That core reorders by itself, but only as far as its queues reach: what waits for a load or a multiply holds a place in them, and
// the counters and addresses behind it come too late for the next turn of a loop.
class Scheduler {
public:
    // stop[k]: 1 when another stretch starts at instruction k, 2 when k itself has to stay where it is.
    Scheduler(Vec<u32>& code, const Vec<u8>& stop) : code_(code), stop_(stop) {
        from.resize(code.size());
        for (usize k = 0; k < code.size(); ++k) from[k] = u32(k);
    }
    Vec<u32> from; // the old place of each instruction

    void run() {
        for (usize k = 0; k < code_.size();) {
            if (stop_[k] == 2 || !decode(code_[k], at_[0])) {
                ++k;
                continue;
            }
            usize n = 1;
            while (n < most && k + n < code_.size() && !stop_[k + n] && decode(code_[k + n], at_[n])) ++n;
            if (n > 2) stretch(k, n);
            k += n;
        }
    }

private:
    enum Unit : u8 { Alu, Memory, Slow, Float };
    struct Op {
        u64 reads, writes; // 32 integer registers, then the float ones
        Unit unit;
        u8 latency;
        bool store;
        u8 base, size;
        i32 off;
    };
    static constexpr usize most = 64;
    Vec<u32>& code_;
    const Vec<u8>& stop_;
    Op at_[most];

    static bool decode(u32 w, Op& o) {
        const u32 op = w & 0x7F, d = w >> 7 & 31, f3 = w >> 12 & 7, a = w >> 15 & 31, b = w >> 20 & 31, f7 = w >> 25;
        const auto x = [](u32 r) { return r ? u64(1) << r : 0; };
        const auto f = [](u32 r) { return u64(1) << (32 + r); };
        o = {0, 0, Alu, 1, false, 0, 0, 0};
        switch (op) {
            case 0x37: o.writes = x(d); break;
            case 0x13:
            case 0x1B:
                o.reads = x(a), o.writes = x(d);
                if (f3 == 1 && w >> 22 == 0x180) o.unit = Slow, o.latency = 4; // clz, ctz, cpop
                break;
            case 0x33:
            case 0x3B:
                o.reads = x(a) | x(b), o.writes = x(d);
                if (f7 == 1) o.unit = Slow, o.latency = f3 < 4 ? 4 : 12;
                else if (f7 == 5 && f3 < 4) o.unit = Slow, o.latency = 4;
                break;
            case 0x03:
            case 0x07:
                if (op == 0x07 && f3 != 2 && f3 != 3) return false;
                o.reads = x(a), o.writes = op == 0x07 ? f(d) : x(d);
                o.unit = Memory, o.latency = 3, o.base = u8(a), o.size = u8(1 << (f3 & 3)), o.off = i32(w) >> 20;
                break;
            case 0x23:
            case 0x27:
                if (op == 0x27 && f3 != 2 && f3 != 3) return false;
                o.reads = x(a) | (op == 0x27 ? f(b) : x(b)), o.store = true;
                o.unit = Memory, o.base = u8(a), o.size = u8(1 << (f3 & 3)), o.off = (i32(w) >> 25) * 32 + i32(d);
                break;
            case 0x43:
            case 0x47:
            case 0x4B:
            case 0x4F: o = {f(a) | f(b) | f(w >> 27), f(d), Float, 8, false, 0, 0, 0}; break;
            case 0x53: {
                const u32 kind = f7 >> 2;
                o.unit = Float, o.latency = 6;
                if (kind <= 5) o.reads = f(a) | f(b), o.writes = f(d);
                else if (kind == 0x08 || kind == 0x0B) o.reads = f(a), o.writes = f(d);
                else if (kind == 0x14) o.reads = f(a) | f(b), o.writes = x(d);
                else if (kind == 0x18 || kind == 0x1C) o.reads = f(a), o.writes = x(d);
                else if (kind == 0x1A || kind == 0x1E) o.reads = x(a), o.writes = f(d);
                else return false;
                if (kind == 3 || kind == 0x0B) o.latency = 34;
                break;
            }
            default: return false;
        }
        return !(o.writes & x(2)); // the stack pointer moves alone
    }

    void stretch(usize start, usize n) {
        u64 before[most]; // who has to come first
        usize last_write[64], version[64] = {};
        std::ranges::fill(last_write, SIZE_MAX);
        u64 readers[64] = {}, stores = 0, loads = 0;
        usize base_version[most];
        u32 rest[most];
        for (usize k = 0; k < n; ++k) {
            const Op& o = at_[k];
            before[k] = 0;
            for (u64 m = o.reads; m; m &= m - 1)
                if (const usize r = usize(std::countr_zero(m)); last_write[r] != SIZE_MAX) before[k] |= u64(1) << last_write[r];
            for (u64 m = o.writes; m; m &= m - 1) {
                const usize r = usize(std::countr_zero(m));
                if (last_write[r] != SIZE_MAX) before[k] |= u64(1) << last_write[r];
                before[k] |= readers[r];
            }
            if (o.unit == Memory) {
                base_version[k] = version[o.base];
                for (u64 m = o.store ? stores | loads : stores; m; m &= m - 1) {
                    const usize e = usize(std::countr_zero(m));
                    const Op& p = at_[e];
                    const bool apart = p.base == o.base && base_version[e] == base_version[k] && (p.off + p.size <= o.off || o.off + o.size <= p.off);
                    if (!apart) before[k] |= u64(1) << e;
                }
                (o.store ? stores : loads) |= u64(1) << k;
            }
            for (u64 m = o.reads; m; m &= m - 1) readers[std::countr_zero(m)] |= u64(1) << k;
            for (u64 m = o.writes; m; m &= m - 1) {
                const usize r = usize(std::countr_zero(m));
                last_write[r] = k, readers[r] = 0, ++version[r];
            }
        }
        // The longest way from here to the end.
        for (usize k = 0; k < n; ++k) rest[k] = at_[k].latency;
        for (usize k = n; k-- > 0;)
            for (u64 m = before[k]; m; m &= m - 1) {
                const usize e = usize(std::countr_zero(m));
                rest[e] = std::max(rest[e], delay(e, k) + rest[k]);
            }
        u32 ready[most] = {}, busy[4] = {}, now = 0;
        usize order[most], done = 0;
        u64 left = n == 64 ? ~u64(0) : (u64(1) << n) - 1;
        while (left) {
            for (int slot = 0; slot < 2; ++slot) {
                usize best = SIZE_MAX;
                for (u64 m = left; m; m &= m - 1) {
                    const usize k = usize(std::countr_zero(m));
                    if (before[k] & left || ready[k] > now || busy[at_[k].unit] > now) continue;
                    if (best == SIZE_MAX || rest[k] > rest[best]) best = k;
                }
                if (best == SIZE_MAX) break;
                const Op& o = at_[best];
                if (o.unit == Memory || o.unit == Slow) busy[o.unit] = now + 1;
                if (o.unit == Float) busy[Float] = now + o.latency;
                left &= ~(u64(1) << best);
                order[done++] = best;
                for (u64 m = left; m; m &= m - 1)
                    if (const usize k = usize(std::countr_zero(m)); before[k] >> best & 1) ready[k] = std::max(ready[k], now + delay(best, k));
            }
            ++now;
        }
        u32 words[most], olds[most];
        for (usize k = 0; k < n; ++k) words[k] = code_[start + order[k]], olds[k] = from[start + order[k]];
        std::copy(words, words + n, code_.begin() + isize(start));
        std::copy(olds, olds + n, from.begin() + isize(start));
    }
    // How long `later` waits for `first`. Only a value takes time: an instruction that writes the register again just comes behind.
    u32 delay(usize first, usize later) const {
        const Op &a = at_[first], &b = at_[later];
        if (!(a.writes & b.reads)) return 0;
        return a.unit == Memory && b.unit != Alu && b.unit != Memory ? 5 : a.latency;
    }
};

}
