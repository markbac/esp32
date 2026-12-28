// Runs on the PC, from c5-probe:
//   g++ -std=c++17 test/test_link.cpp -o build/test_link && build/test_link
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "../src/link_watch.h"

int main() {
  const uint32_t Q = LinkWatch::QUIET_MS;
  {  // a router that never answers pings must not cause rejoins
    LinkWatch w;
    for (uint32_t t = 0; t < 20 * Q; t += 1000) assert(!w.stuck(t, false));
  }
  {  // a few lost replies are normal; a long silence is not
    LinkWatch w;
    w.heard(1000);
    assert(!w.stuck(1000 + Q - 1, false));
    assert(w.stuck(1000 + Q, false));
    // no help: waits twice as long, up to the limit
    assert(!w.stuck(1000 + 3 * Q - 1, false));
    assert(w.stuck(1000 + 3 * Q, false));
    uint32_t t = 1000 + 3 * Q, last = t, gap = 0;
    for (; t < 100 * Q; t += 1000)
      if (w.stuck(t, false)) gap = t - last, last = t;
    assert(gap >= LinkWatch::QUIET_MAX_MS && gap < LinkWatch::QUIET_MAX_MS + 1000);
    // an answer brings back the short wait
    w.heard(t);
    assert(w.stuck(t + Q, false));
  }
  {  // time spent disconnected or scanning doesn't count
    LinkWatch w;
    w.heard(0);
    assert(!w.stuck(5 * Q, true));
    assert(!w.stuck(6 * Q - 1, false));
    assert(w.stuck(6 * Q, false));
  }
  {  // the millisecond clock wraps after 49 days
    LinkWatch w;
    w.heard(0xFFFFF000u);
    assert(!w.stuck(0x100, false));
    assert(w.stuck(0xFFFFF000u + Q, false));
  }
  puts("link: ok");
}
