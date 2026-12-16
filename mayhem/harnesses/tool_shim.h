// Force-included (-include) into the standalone converters under tools/ that the binary2txt and
// stl-bin2txt harnesses link in-process (their main() renamed with -Dmain=...). The tools are
// one-shot programs that return from main() on errors without closing their FILE handles; this
// shim records every fopen() so the harness can close what a run left open, and no descriptor
// survives into the next input.
#pragma once
#include <cerrno>
#include <cstdio>

FILE *lmpfuzz_tool_fopen(const char *path, const char *mode);
int lmpfuzz_tool_fclose(FILE *fp);
void lmpfuzz_tool_close_all();

#define fopen lmpfuzz_tool_fopen
#define fclose lmpfuzz_tool_fclose
