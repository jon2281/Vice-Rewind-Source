// Generic stat journal, named relationship and heat fields, and a read-only
// comparison of score snapshots. This does not establish Criminal Profile rollback.
#pragma once
#include <windows.h>

#include <cstdint>

namespace stats {

struct StatId {
    uint32_t a = 0, b = 0, c = 0;
};

bool install(HMODULE module);
void clock(double now);
void recordWorld(double now);
void clear();
// Count generic inverse operations and named-field changes confirmed by readback.
// Score samples are observational only. They are never written or counted.
int rewindTo(double cursor);
// Script thread. Latest result only, without values or identifiers.
const char* report();

}  // namespace stats
