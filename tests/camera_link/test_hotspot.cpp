#include "hotspot.h"
#include "wifi_stubs.h"

int main() {
    using namespace snapshake::hotspot;
    SnapBadge::WlanCredentials ap;
    ap.valid = true;
    ap.ssid = "test";
    const auto keep = [] { return false; };
    assert(!join(ap, 0, keep) && !starts);
    assert(!join(ap, 1000, [] { return true; }) && !starts);
    online = false;
    assert(!join(ap, 1000, [] { return clockMs >= 300; }));
    assert(clockMs == 300 && wipes == 1 && releases == 1);
    assert(!join(ap, 500, keep) && releases == 2);
    online = true;
    delayedStop = true;
    assert(join(ap, 1000, keep));
    leave();
    leave();  // scope guard after an earlier leave
    assert(wipes == 3 && stops == 3 && releases == 2);
    assert(!join(ap, 1000, keep) && starts == 3);
    stopped();
    delayedStop = false;
    assert(join(ap, 1000, keep) && releases == 3 && starts == 4);
    leave();
    leave();
    assert(releases == 4 && wipes == 4);
    std::puts("hotspot PASSED");
}
