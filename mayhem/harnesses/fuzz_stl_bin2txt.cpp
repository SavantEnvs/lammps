// tools/stl_bin2txt.cpp: the converter from binary STL (80-byte title, triangle count, 50-byte
// facets) to text STL. Its main() is compiled in as stl_bin2txt_main (build.sh:
// -Dmain=stl_bin2txt_main, with tool_shim.h force-included). The input is a binary STL file: it
// is written to a fresh temp file under $TMPDIR, converted to /dev/null, and removed.
#include "lmp_fuzz_common.h"

#include <fcntl.h>

int stl_bin2txt_main(int argc, char **argv);
void lmpfuzz_tool_close_all();

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
  int fd = open("/dev/null", O_WRONLY);    // discard the tool's progress messages
  if (fd >= 0) dup2(fd, 1);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  std::string path = lmpfuzz::write_tmp(data, size, ".stl");
  if (path.empty()) return 0;
  std::string name0 = "stl_bin2txt", out = "/dev/null";
  char *argv[] = {&name0[0], &path[0], &out[0], nullptr};
  stl_bin2txt_main(3, argv);
  lmpfuzz_tool_close_all();
  unlink(path.c_str());
  return 0;
}
