// read_dump: dump-file readers (src/read_dump.cpp, reader_native.cpp text and binary,
// reader_xyz.cpp). Byte 0 picks the reader: native text, native binary (LAMMPS selects it by the
// ".bin" suffix) or xyz; the rest is the dump file, read into a small existing system.
#include "lmp_fuzz_common.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  if (size < 1) return -1;
  static const std::string pre = "units lj\n"
                                 "region box block 0 10 0 10 0 10\n"
                                 "create_box 2 box\n"
                                 "create_atoms 1 random 8 4711 NULL\n"
                                 "mass * 1.0\n";
  switch (data[0] % 3) {
    case 0:
      lmpfuzz::run_with_file(pre, "read_dump", " 0 x y z vx vy vz box yes add yes", data + 1,
                             size - 1, ".dump");
      break;
    case 1:
      lmpfuzz::run_with_file(pre, "read_dump", " 0 x y z vx vy vz box yes add yes", data + 1,
                             size - 1, ".bin");
      break;
    default:
      lmpfuzz::run_with_file(pre, "read_dump", " 0 x y z box no add yes format xyz", data + 1,
                             size - 1, ".xyz");
      break;
  }
  return 0;
}
