// create_atoms mesh: STL triangle meshes, ASCII and binary (src/stl_reader.cpp and the mesh
// path of src/create_atoms.cpp). The input is the STL file.
#include "lmp_fuzz_common.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static const std::string pre = "units lj\n"
                                 "region box block -10 10 -10 10 -10 10\n"
                                 "create_box 1 box\n"
                                 "mass 1 1.0\n";
  lmpfuzz::run_with_file(pre, "create_atoms 1 mesh", " units box", data, size, ".stl");
  return 0;
}
