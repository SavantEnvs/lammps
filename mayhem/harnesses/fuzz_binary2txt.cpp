// tools/binary2txt.cpp: the converter for LAMMPS binary dump files (magic string, format
// revision, endian/unit-style/time headers, box bounds, column string and per-processor chunks of
// doubles). Its main() is compiled in as binary2txt_main (build.sh: -Dmain=binary2txt_main, with
// tool_shim.h force-included). The input is a binary dump file: it is written to a fresh temp file
// under $TMPDIR and converted; the tool writes "<file>.txt" next to it, and both are removed.
#include "lmp_fuzz_common.h"

#include <fcntl.h>

int binary2txt_main(int narg, char **arg);
void lmpfuzz_tool_close_all();

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  // The tool prints a line per timestep to stdout; discard it.
  int fd = open("/dev/null", O_WRONLY);
  if (fd >= 0) dup2(fd, 1);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  std::string path = lmpfuzz::write_tmp(data, size, ".bin");
  if (path.empty()) return 0;
  std::string name0 = "binary2txt";
  char *argv[] = {&name0[0], &path[0], nullptr};
  binary2txt_main(2, argv);
  lmpfuzz_tool_close_all();
  unlink((path + ".txt").c_str());
  unlink(path.c_str());
  return 0;
}
