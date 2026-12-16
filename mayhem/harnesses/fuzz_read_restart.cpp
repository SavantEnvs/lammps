// read_restart: LAMMPS binary restart files (src/read_restart.cpp header/type/force-field/atom
// sections, atom_vec unpack_restart, pair/bond style read_restart). The input is the file.
#include "lmp_fuzz_common.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  lmpfuzz::run_with_file("", "read_restart", "", data, size, ".restart", "run 0\n");
  return 0;
}
