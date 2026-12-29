// Local Vice Air integration for Tenet-VI v0.8.7. GPL-3.0.
// Run in an isolated process. No ViceHook, ASI, game, audio or external player.
#include "vice_air.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::printf("Failure on line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static const volatile unsigned char* view;
template<class T>
T readField(size_t offset) {
    return *reinterpret_cast<const volatile T*>(view + offset);
}

static void expect(DWORD phase, DWORD serial, ULONGLONG started, DWORD back) {
    const LONG rev = readField<LONG>(0);
    CHECK(rev != 0 && !(rev & 1));
    MemoryBarrier();
    CHECK(readField<DWORD>(4) == 0x31544156u);
    CHECK(readField<DWORD>(8) == phase);
    CHECK(readField<DWORD>(12) == serial);
    CHECK(readField<ULONGLONG>(16) == started);
    CHECK(readField<ULONGLONG>(24) >= started);
    CHECK(readField<ULONGLONG>(24) <= GetTickCount64());
    if (phase == 1) CHECK(readField<ULONGLONG>(24) == started);
    CHECK(readField<DWORD>(32) == back);
    for (size_t i = 36; i < 64; ++i) CHECK(view[i] == 0);
    MemoryBarrier();
    CHECK(rev == readField<LONG>(0));
}

int main() {
    vice_air::Publisher writer;
    writer.start(); writer.cancel(); writer.finish(0); writer.close();
    CHECK(writer.open() && writer.open());
    wchar_t name[64];
    CHECK(swprintf_s(name, L"Local\\ViceAirTenetV1_%lu", GetCurrentProcessId()) > 0);
    HANDLE reader = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    CHECK(reader);
    const void* raw = MapViewOfFile(reader, FILE_MAP_READ, 0, 0, 64);
    CHECK(raw);
    view = static_cast<const volatile unsigned char*>(raw);
    DWORD serial = readField<DWORD>(12);
    expect(0, serial, 0, 0);
    ULONGLONG started = 0;
    auto begin = [&]() {
        const LONG rev = readField<LONG>(0);
        if (++serial == 0) ++serial;
        const ULONGLONG now = GetTickCount64();
        writer.start(); writer.start();
        CHECK(readField<LONG>(0) == rev + 2);
        started = readField<ULONGLONG>(16);
        CHECK(started >= now);
        expect(1, serial, started, 0);
    };
    auto end = [&](double backSeconds, DWORD ms) {
        const LONG rev = readField<LONG>(0);
        writer.finish(backSeconds);
        writer.finish(1.0); writer.cancel();
        CHECK(readField<LONG>(0) == rev + 2);
        expect(2, serial, started, ms);
    };
    begin(); end(0.0, 0);
    begin(); end(3.2347, 3235);
    begin(); end(100.5432 - 95.2918, 5251);
    begin(); end(15.0, 15000);
    begin(); end(15.039, 15039);
    begin(); writer.cancel(); writer.finish(2.0); expect(0, serial, started, 0);
    begin(); writer.finish(-0.04); expect(0, serial, started, 0);
    begin(); writer.finish(20); expect(0, serial, started, 0);
    begin(); writer.finish(std::numeric_limits<double>::quiet_NaN()); expect(0, serial, started, 0);
    begin(); writer.close(); writer.close(); expect(0, serial, started, 0);
    const DWORD old = serial;
    CHECK(writer.open());
    serial = readField<DWORD>(12);
    expect(0, serial, 0, 0);
    begin(); CHECK(old != serial); end(3.75, 3750);
    writer.close(); expect(0, serial, started, 0);
    CHECK(UnmapViewOfFile(raw)); CHECK(CloseHandle(reader));
    CHECK(!OpenFileMappingW(FILE_MAP_READ, FALSE, name));
    std::puts("Vice Air: read-only packet, timing, duplicate handling, cancel, reload and cleanup passed");
}
