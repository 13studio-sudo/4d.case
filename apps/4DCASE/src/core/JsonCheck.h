// Included before every C++ file of this program (see CMakeLists.txt).
// nlohmann/json checks its own use with assert, which a release build leaves out: reading a missing value of a constant
// object then ends the program. Here such a check throws instead, so a wrong request gets an error as its answer.
#pragma once
#include <stdexcept>
#pragma GCC diagnostic ignored "-Wterminate"      // some of the checks stand in functions that may not throw
#define JSON_ASSERT(x) ((x) ? void(0) : throw std::invalid_argument("a value is missing or has the wrong type"))
