#pragma once
#include "vice_home_layout.hpp"
#include <cstdint>

namespace vicehome {
// Script thread owns start/stop. Layout delivery is on the UI loading thread.
struct Report { Layout result; unsigned count; unsigned layouts=0; unsigned landmarks=0; };
bool start(bool buttons=false) noexcept;
bool selectable() noexcept;
Report report() noexcept;
void stop() noexcept;
inline bool ready() noexcept {return report().result==Layout::installed;}
} // namespace vicehome
