// pair_style table: tabulated-potential files (src/pair_table.cpp read_table/param_extract/
// spline setup, src/table_file_reader.cpp, potential_file_reader.cpp, text_file_reader.cpp).
// Byte 0 picks the interpolation style (lookup, linear, spline); the rest is the table file,
// whose section keyword must be FUZZ. The table is then used for one force evaluation (run 0).
#include "lmp_fuzz_common.h"

static const char *styles[] = {"lookup", "linear", "spline"};

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1) return -1;
  std::string pre = std::string("units lj\n"
                                "lattice fcc 0.8442\n"
                                "region box block 0 2 0 2 0 2\n"
                                "create_box 1 box\n"
                                "create_atoms 1 box\n"
                                "mass 1 1.0\n"
                                "pair_style table ") +
      styles[data[0] % 3] + " 1000\n";
  lmpfuzz::run_with_file(pre, "pair_coeff 1 1", " FUZZ", data + 1, size - 1, ".table", "run 0\n");
  return 0;
}
