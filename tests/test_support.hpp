#pragma once

#include <cstdio>
#include <cstdlib>

inline void check(bool pass, const char* expression, int line) {
  if (pass) return;
  std::fprintf(stderr, "line %d: %s\n", line, expression);
  std::abort();
}

#define CHECK(...) check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __LINE__)
