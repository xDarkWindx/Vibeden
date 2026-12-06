// SPDX-License-Identifier: GPL-3.0-or-later

// EDEN_JIT_CHEAP_BARRIERS / FRITCHII_JIT_CHEAP_BARRIERS (boot, default 1): cheaper ordered loads
// and memory barriers on x86-64 hosts, ported from zortos293/Lichii #1327 / Frizti/Fritchii.
//   0 = exact: ordered loads are a locked xadd, every DMB is an mfence (original behavior).
//   1 = default: plain loads for LDAR/LDAPR/LDAXR (and A32 LDA/LDAEX) up to 64 bits, and
//       DMB *LD / DMB *ST emit nothing.
//   2 = only the plain ordered loads.
//   3 = only the DMB *LD / DMB *ST change.
// x86-64 keeps loads in order with later loads and stores, and stores in order with later stores
// (TSO), so an acquire load is a plain load and a load-only or store-only barrier has nothing to
// add. Ordered stores stay xchg (a full barrier), so STLR then LDAR stays ordered; a full DMB and
// every DSB keep their mfence; 128-bit ordered loads keep lock cmpxchg16b.

#pragma once

#include <cstdlib>

#include "common/logging.h"

namespace Dynarmic::Fritchii {

/// EDEN_JIT_CHEAP_BARRIERS (fallback FRITCHII_JIT_CHEAP_BARRIERS), read once per process (0..3, default 1).
inline int CheapBarriersMode() {
    static const int mode = [] {
        const char* text = std::getenv("EDEN_JIT_CHEAP_BARRIERS");
        if (text == nullptr || *text == '\0') {
            text = std::getenv("FRITCHII_JIT_CHEAP_BARRIERS");
        }
        const int value = (text == nullptr || *text == '\0') ? 1 : std::atoi(text);
        if (value < 0 || value > 3) {
            LOG_WARNING(Core_ARM, "EDEN_JIT_CHEAP_BARRIERS={} is outside 0..3, using 1", value);
            return 1;
        }
        LOG_INFO(Core_ARM, "JIT cheap barriers (EDEN_JIT_CHEAP_BARRIERS={}): {}", value,
                 value == 0   ? "off (exact locked loads and full mfence on every DMB)"
                 : value == 1 ? "plain ordered loads, no barrier for DMB LD/ST"
                 : value == 2 ? "plain ordered loads"
                              : "no barrier for DMB LD/ST");
        return value;
    }();
    return mode;
}

/// Ordered and exclusive loads of up to 64 bits are a plain mov (modes 1 and 2).
inline bool PlainOrderedLoads() {
    const int mode = CheapBarriersMode();
    return mode == 1 || mode == 2;
}

/// DMB with CRm<1:0> = 01 (loads) or 10 (stores) emits nothing (modes 1 and 3).
inline bool SkipLoadStoreDmb() {
    const int mode = CheapBarriersMode();
    return mode == 1 || mode == 3;
}

}  // namespace Dynarmic::Fritchii
