// Proves the test chain (build, link, run) until real tests replace it.
#include "doctest/doctest.h"

TEST_CASE("the test runner runs") { CHECK(1 + 1 == 2); }
