#include <initializer_list>
#include "recovery.h"
#include <cassert>
#include <cstdio>

int main() {
  for (auto first : {CAMERA_LINK_OK, CAMERA_LINK_NOT_FOUND, CAMERA_LINK_OFF, CAMERA_LINK_BOND_REJECTED}) {
    int scans = 0, attempts = 0;
    auto result = snapshake::reconnect([&] { return ++attempts == 1 ? first : CAMERA_LINK_OK; },
        [&](int ms) { assert(ms == 500); return ++scans == 4; }, [] { return 20000; }, [] { return false; });
    const bool retry = first == CAMERA_LINK_NOT_FOUND;
    assert(attempts == (retry ? 2 : 1) && scans == (retry ? 4 : 0));
    assert(result == (retry ? CAMERA_LINK_OK : first));
  }
  for (int scenario = 0; scenario < 4; ++scenario) {
    int attempts = 0, scans = 0;
    auto result = snapshake::reconnect([&] { ++attempts; return CAMERA_LINK_NOT_FOUND; },
        [&](int) { ++scans; return scenario != 0; },
        [&] { return scenario == 1 ? 9499 : 20000; }, [&] { return scenario == 2 && scans; });
    assert(attempts == (scenario == 3 ? 2 : 1));
    assert(scans == (scenario == 0 ? 6 : scenario == 1 ? 0 : 1));
    assert(result == (scenario == 2 ? CAMERA_LINK_CANCELLED : CAMERA_LINK_NOT_FOUND));
  }
  for (int success : {0, 1, 5}) {
    int writes = 0, reads = 0, drops = 0;
    bool ok = snapshake::closeHotspot([&] { return ++writes > 1; },
        [&] { return ++reads == success; }, [&] { ++drops; }, [](int delay) { assert(delay == 150); });
    assert(ok == (success > 0) && drops == writes - ok);
    assert(writes == (success == 1 ? 2 : 3) && reads == (success ? success : 6));
  }
  puts("BLE recovery and hotspot readback PASSED");
}
