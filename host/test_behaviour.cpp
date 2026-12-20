// Unit tests for layer-name behaviour:
//   g++ -std=c++11 -I../lib/layers/src -o test_behaviour test_behaviour.cpp ../lib/layers/src/behaviour.cpp && ./test_behaviour
#include "behaviour.h"
#include <math.h>
#include <stdio.h>
static int fails = 0;
static void check(const char *name, float knob, float secs, const char *disp, float expect, int errs, float pvx = NAN, float pvy = NAN) {
  Inputs in; in.set("knob", knob); in.set("seconds", secs);
  Behaviour b = parse_behaviour(name, in);
  float v = b.moves() ? property_value(b, "rotate", in) : NAN;
  bool ok = b.display_name == disp && (int)b.errors.size() == errs && (isnan(expect) ? !b.moves() : fabsf(v - expect) < 1e-4f) &&
            (isnan(pvx) ? !b.has_pivot : (b.has_pivot && b.pivot_x == pvx && b.pivot_y == pvy));
  printf("%s  %-48s -> '%s' rotate=%g pivot=%s errors=%zu %s\n", ok ? "ok  " : "FAIL", name, b.display_name.c_str(), v,
         b.has_pivot ? "yes" : "no", b.errors.size(), b.errors.empty() ? "" : b.errors[0].c_str());
  fails += !ok;
}
int main() {
  check("Red square {rotate=1knob; pivot=70,270}", 3, 0, "Red square", 3, 0, 70, 270);
  check("Yellow triangle {rotate=-6seconds; pivot=275,155}", 0, 10, "Yellow triangle", -60, 0, 275, 155);
  check("Background", 0, 0, "Background", NAN, 0);
  check("A {rotate=45+3knob}", 2, 0, "A", 51, 0);
  check("A {rotate=0.5(knob+seconds)}", 2, 4, "A", 3, 0);
  check("A {rotate=(knob)2}", 3, 0, "A", 6, 0);
  check("A {rotate=-knob}", 3, 0, "A", -3, 0);
  check("A {rotate=2 knob}", 3, 0, "A", 6, 0);
  check("A {ROTATE=2KNOB}", 3, 0, "A", 6, 0);
  check("A {rotate=knob*2}", 3, 0, "A", 6, 0);                 // PDF-only spellings still work
  check("A {rotate: knob * 2}", 3, 0, "A", 6, 0);
  check("A {pivot=10, 20}", 0, 0, "A", NAN, 0, 10, 20);
  check("A {spin=knob}", 0, 0, "A", NAN, 1);
  check("A {rotate=wheel}", 0, 0, "A", NAN, 1);
  check("A {rotate=knob+}", 0, 0, "A", NAN, 1);
  check("A {rotate=(knob}", 0, 0, "A", NAN, 1);
  check("A {rotate knob}", 0, 0, "A", NAN, 1);
  check("A {pivot=10}", 0, 0, "A", NAN, 1);
  check("A {rotate=knob", 0, 0, "A", NAN, 1);
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
