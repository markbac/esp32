// g++ -std=c++17 -Wall -Wextra -static -o rules test/host/screen_rules_test.cpp && ./rules
#include "../../src/panel/screen_rules.h"

static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; printf("line %d: %s\n", __LINE__, #x); } } while (0)

int main() {
  ScreenRules r;
  CHECK(screenLevel(r, 12 * 60, false) == 200);
  CHECK(screenLevel(r, 2 * 60, false) == 200);  // No sleep or dimming until told.

  CHECK(parseScreenRules("204,64,1020,507,1,1380,420", r));
  CHECK(screenLevel(r, 12 * 60, false) == 204);
  CHECK(screenLevel(r, 1019, false) == 204);
  CHECK(screenLevel(r, 1020, false) == 64);
  CHECK(screenLevel(r, 1379, false) == 64);
  CHECK(screenLevel(r, 1380, false) == 0);
  CHECK(screenLevel(r, 0, false) == 0);
  CHECK(screenLevel(r, 0, true) == 64);  // Touched at night: on, but dim.
  CHECK(screenLevel(r, 419, false) == 0);
  CHECK(screenLevel(r, 420, false) == 64);
  CHECK(screenLevel(r, 507, false) == 204);
  CHECK(screenLevel(r, -1, false) == 204);  // The clock isn't set yet.

  const char *const WRONG[] = {"", "x", "204", "204,64,1020,507,1,1380", "204,64,1020,507,1,1380,420,9", "0,64,-1,-1,0,1380,420", "204,0,-1,-1,0,1380,420",
                               "256,64,-1,-1,0,1380,420", "204,64,-1,507,0,1380,420", "204,64,1440,507,0,1380,420", "204,64,-1,-1,2,1380,420", "204,64,-1,-1,1,1380,1440"};
  for (const char *w : WRONG) {
    ScreenRules same = r;
    if (parseScreenRules(w, same)) ++bad, printf("accepted: %s\n", w);
    CHECK(same.day == r.day && same.dimFrom == r.dimFrom);
  }

  CHECK(parseScreenRules("204,64,-1,-1,1,60,360", r));
  CHECK(screenLevel(r, 59, false) == 204 && screenLevel(r, 60, false) == 0 && screenLevel(r, 360, false) == 204);
  CHECK(parseScreenRules("204,64,-1,-1,1,60,60", r));
  CHECK(screenLevel(r, 60, false) == 204);
  printf(bad ? "%d failed\n" : "all passed\n", bad);
  return bad != 0;
}
