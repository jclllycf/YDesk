#include "y-search-placement.h"
#include <cassert>
int wmain() {
    auto p = YSearchPlace(0,45,2560,1509,1520,1287,1335,144);
    assert(p.valid && p.x == 636 && p.y == 174);
    p = YSearchPlace(-1920,30,0,1040,1020,800,700,96);
    assert(p.valid && p.x == -1360 && p.y == 320);
    p = YSearchPlace(0,60,3840,2100,2080,1600,1700,192);
    assert(p.valid && p.x == 1120 && p.y == 380);
    p = YSearchPlace(0,30,1920,1040,700,800,900,96);
    assert(p.valid && p.y == 30);
    assert(!YSearchPlace(0,30,1920,1040,1020,100,100,96).valid);
    assert(!YSearchPlace(0,30,1920,1040,1020,2000,700,96).valid);
    assert(!YSearchPlace(0,30,1920,1040,10,800,700,96).valid);
    assert(!YSearchPlace(0,30,1920,1040,5000,800,700,96).valid);
    assert(!YSearchPlace(0,30,1920,1040,1020,800,700,0).valid);
    return 0;
}
