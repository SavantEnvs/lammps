// Bookkeeping for tool_shim.h: the open FILE handles of the current run of a tools/ converter.
#include <cstdio>
#include <set>

static std::set<FILE *> open_files;

FILE *lmpfuzz_tool_fopen(const char *path, const char *mode)
{
  FILE *fp = fopen(path, mode);
  if (fp) open_files.insert(fp);
  return fp;
}

int lmpfuzz_tool_fclose(FILE *fp)
{
  open_files.erase(fp);
  return fclose(fp);
}

void lmpfuzz_tool_close_all()
{
  for (FILE *fp : open_files) fclose(fp);
  open_files.clear();
}
