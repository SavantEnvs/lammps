// read_data: LAMMPS data files (src/read_data.cpp, atom.cpp data_* parsers, atom_vec_*.cpp,
// label maps, force-field coefficient sections). Byte 0 picks the atom_style the data file is
// read with (the data-file layout depends on it); the rest is the data file.
#include "lmp_fuzz_common.h"

static const char *styles[] = {"atomic", "charge", "full",      "molecular", "bond",
                               "angle",  "sphere", "ellipsoid", "dipole",    "hybrid sphere charge",
                               "line",   "tri"};

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1) return -1;
  const char *style = styles[data[0] % (sizeof(styles) / sizeof(styles[0]))];
  bool twod = (strcmp(style, "line") == 0);
  std::string pre =
      std::string("units real\n") + (twod ? "dimension 2\n" : "") + "atom_style " + style + "\n";
  lmpfuzz::run_with_file(pre, "read_data", "", data + 1, size - 1, "", "run 0\n");
  return 0;
}
