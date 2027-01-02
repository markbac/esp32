// Runs on the PC: see tools/test.sh
#undef NDEBUG
#include <assert.h>
#include <string>
#include "../include/meter_data.h"

static std::string W(float w) { char b[6]; wattsText(w, b); return b; }
static std::string K(float v) { char b[24]; kwhText(v, b, sizeof b); return b; }
static std::string C(float v, bool e) { char b[24]; costText(v, e, b, sizeof b); return b; }
static std::string A(uint32_t age) { char b[24]; ageText(1000000, 1000000 + age, b, sizeof b); return b; }

int main() {
  MeterData d;
  assert(meterParse(R"({"elec":{"w":1176,"w_at":1798284241,"kwh":11.36,"gbp":4.52,"at":1798284241,"est":true},
                       "gas":{"kwh":0,"gbp":0.3,"at":1798283792}})", d));
  assert(d.watts == 1176 && d.wattsAt == 1798284241u && d.costEstimated && d.gasKwh == 0 && d.gasAt == 1798283792u);
  // Rubbish, a 404 page or a cut-off reply leave the last figures alone.
  for (const char *bad : {"", "Not found", "{}", "[]", "{\"elec\":{\"w\":1", "{\"elec\":{}}"})
    assert(!meterParse(bad, d) && d.watts == 1176);
  assert(meterParse(R"({"elec":{"w":null,"w_at":null,"kwh":null,"gbp":null,"at":null,"est":false},
                       "gas":{"kwh":null,"gbp":null,"at":null}})", d));
  assert(isnan(d.watts) && isnan(d.gasGbp) && d.wattsAt == 0);

  assert(W(0) == "    0" && W(922.4f) == "  922" && W(12345) == "12345" && W(1e6) == "99999" && W(-5) == "    0" && W(NAN) == "     ");
  assert(K(11.36f) == "11.4 kWh" && K(0) == "0.0 kWh" && K(123.4f) == "123 kWh" && K(NAN) == "--");
  assert(C(4.52f, true) == "~\xC2\xA3""4.52" && C(0.3f, false) == "\xC2\xA3""0.30" && C(NAN, true) == "--");
  assert(A(59) == "0 min old" && A(720) == "12 min old" && A(7200) == "2 h old" && A(3 * 86400) == "3 days old");

  assert(meterOld(0, 100, 5) && meterOld(100, 106, 5) && !meterOld(100, 105, 5) && !meterOld(110, 100, 5));
  MeterData y;
  y.watts = 500; y.elecKwh = 30; y.elecGbp = 9; y.elecAt = 999; y.gasKwh = 5; y.gasGbp = 1; y.gasAt = 1001;
  meterDropYesterday(y, 1000);
  assert(isnan(y.elecKwh) && isnan(y.elecGbp) && y.gasKwh == 5 && y.watts == 500);

  assert(powerLevel(999) == POWER_LOW && powerLevel(1000) == POWER_MEDIUM && powerLevel(3000) == POWER_MEDIUM && powerLevel(3001) == POWER_HIGH);
  assert(barPixels(NAN, 300) == 0 && barPixels(2500, 300) == 150 && barPixels(9000, 300) == 300);
  puts("meter tests pass");
}
