// In-process receipts identify the actual seek. A queued command alone never cues speech.
#pragma once
#include <atomic>
#include <cstdint>

namespace vice_tenet {
inline std::atomic<unsigned> requested{0}, confirmed{0};
inline void cancel_restore() noexcept {requested.store(0);}
inline bool current_restore(unsigned id) noexcept {return id && requested.load()==id;}
inline void await_restore(unsigned id) noexcept {confirmed.store(0);requested.store(id);}
inline void confirm_restore(unsigned id) noexcept {if(current_restore(id))confirmed.store(id);}
}
