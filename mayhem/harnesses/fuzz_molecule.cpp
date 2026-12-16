// molecule: molecule template files (src/molecule.cpp), native text format and JSON format.
// LAMMPS picks the JSON parser when the file name ends in ".json"; bit 0 of byte 0 picks that
// suffix, the rest is the molecule file. The template is then placed into the box with
// create_atoms, which exercises the parsed topology.
#include "lmp_fuzz_common.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1) return -1;
  const char *suffix = (data[0] & 1) ? ".json" : ".mol";
  static const std::string pre =
      "units real\n"
      "atom_style full\n"
      "region box block -10 10 -10 10 -10 10\n"
      "create_box 4 box bond/types 4 angle/types 4 dihedral/types 4 improper/types 4 "
      "extra/bond/per/atom 6 extra/angle/per/atom 12 extra/dihedral/per/atom 18 "
      "extra/improper/per/atom 12 extra/special/per/atom 24\n"
      "mass * 1.0\n";
  lmpfuzz::run_with_file(pre, "molecule mol", "", data + 1, size - 1, suffix,
                         "create_atoms 0 single 0.0 0.0 0.0 mol mol 4711 units box\n");
  return 0;
}
