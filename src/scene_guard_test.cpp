// No plugin or game required. The event producer is a stand-in for Vice Air.
#include "scene_guard.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::printf("failed: line %d, %s\n", __LINE__, #x); std::exit(1); } } while (false)
int main() {
    using Edge = vice_scene::Guard::Edge;
    vice_scene::Guard guard;
    wchar_t name[64];
    CHECK(swprintf_s(name, L"Local\\ViceAirSceneV1-%lu", GetCurrentProcessId()) > 0);
    CHECK(!guard.reported());
    CHECK(!OpenEventW(SYNCHRONIZE, FALSE, name)); // Consumer never creates the event.
    CHECK(guard.step(false, 5) == Edge::clear && guard.armed(true, true, true));
    HANDLE radio = CreateEventW(nullptr, TRUE, FALSE, name);
    CHECK(radio && !guard.reported());
    CHECK(SetEvent(radio) && guard.reported() && guard.reported());
    CHECK(guard.step(guard.reported(), 100) == Edge::enter);
    CHECK(guard.step(guard.reported(), 101) == Edge::hold);
    CHECK(!guard.armed(false, false, false));
    CHECK(ResetEvent(radio) && !guard.reported());
    CHECK(guard.step(guard.reported(), 340) == Edge::hold);
    CHECK(SetEvent(radio));
    CHECK(guard.step(guard.reported(), 341) == Edge::hold);
    CHECK(CloseHandle(radio) && !guard.reported()); // A crashed producer cannot leave the reader stuck.
    CHECK(guard.step(guard.reported(), 590) == Edge::hold);
    CHECK(guard.step(guard.reported(), 591) == Edge::leave);
    CHECK(guard.step(false, 592) == Edge::clear);
    CHECK(!guard.armed(true, false, false));
    CHECK(!guard.armed(false, true, true));
    CHECK(!guard.armed(false, false, true));
    CHECK(!guard.armed(false, true, false));
    CHECK(!guard.armed(false, false, false));
    CHECK(guard.armed(false, true, true));
    CHECK(guard.step(true, 1000) == Edge::enter);
    CHECK(guard.step(false, 1300) == Edge::leave);
    CHECK(!guard.armed(true, false, false));
    CHECK(!guard.armed(false, false, false));
    CHECK(guard.armed(true, false, false));
    guard.requireRelease();
    CHECK(!guard.armed(true,false,false));
    CHECK(!guard.armed(false,true,true));
    CHECK(!guard.armed(false,false,false));
    CHECK(guard.armed(false,true,true));
    std::puts("PASS missing radio, delayed producer, jitter, producer unload, release then fresh key or shoulders");
}
