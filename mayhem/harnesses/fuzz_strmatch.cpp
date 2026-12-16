// utils::strmatch() / utils::strfind(): the mini-regex engine in src/utils.cpp, part of the
// public LAMMPS C++ utility API (src/utils.h). LAMMPS matches user-controlled names against
// patterns with it everywhere (style lookups, file-name suffixes, the is_os() variable function).
// Input: pattern, NUL, text (no NUL: the whole input is both pattern and text).
#include "utils.h"

#include <cstdint>
#include <cstring>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  const char *p = reinterpret_cast<const char *>(data);
  const void *nul = memchr(p, 0, size);
  std::string pattern, text;
  if (nul) {
    size_t n = static_cast<const char *>(nul) - p;
    pattern.assign(p, n);
    text.assign(p + n + 1, size - n - 1);
  } else {
    pattern.assign(p, size);
    text = pattern;
  }
  volatile bool m = LAMMPS_NS::utils::strmatch(text, pattern);
  std::string f = LAMMPS_NS::utils::strfind(text, pattern);
  (void) m;
  (void) f;
  return 0;
}
