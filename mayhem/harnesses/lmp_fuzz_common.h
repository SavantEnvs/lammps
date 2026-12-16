// Shared helpers for the LAMMPS libFuzzer harnesses (mayhem/harnesses/*.cpp).
//
// Every harness drives LAMMPS only through its public C library API (src/library.h):
// lammps_open_no_mpi() -> lammps_commands_string() / lammps_eval() -> lammps_close().
// A fresh instance is opened and closed for every input, so no LAMMPS state survives between
// inputs. Files the harness writes go to a fresh mkstemps() name under $TMPDIR (or /tmp) and are
// unlinked before returning. Errors raised by LAMMPS (error->all/one) are C++ exceptions that the
// library API itself catches and records (lammps_has_error); anything else escaping is a finding.
#pragma once

#include "library.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

namespace lmpfuzz {

inline void *open_lmp()
{
  static const char *args[] = {"lmp",   "-log", "none",    "-screen", "none",
                               "-echo", "none", "-nocite", nullptr};
  return lammps_open_no_mpi(8, const_cast<char **>(args), nullptr);
}

// Write data to a unique temp file whose name ends in `suffix` (some LAMMPS readers pick the
// format from the file name: ".json" molecules, ".bin" binary dumps). Returns "" on failure.
inline std::string write_tmp(const uint8_t *data, size_t size, const char *suffix)
{
  const char *dir = getenv("TMPDIR");
  if (!dir || !*dir) dir = "/tmp";
  std::string path = std::string(dir) + "/lmpfuzz-XXXXXX" + suffix;
  int fd = mkstemps(&path[0], (int) strlen(suffix));
  if (fd < 0) return "";
  size_t off = 0;
  while (off < size) {
    ssize_t n = write(fd, data + off, size - off);
    if (n <= 0) break;
    off += (size_t) n;
  }
  close(fd);
  return path;
}

// Run `preamble`, then `cmd_prefix "<path>" cmd_suffix` on a fresh instance (`path` holding the
// input bytes), then `postamble` if no error was raised so far.
inline void run_with_file(const std::string &preamble, const std::string &cmd_prefix,
                          const std::string &cmd_suffix, const uint8_t *data, size_t size,
                          const char *suffix, const std::string &postamble = "")
{
  std::string path = write_tmp(data, size, suffix);
  if (path.empty()) return;
  void *h = open_lmp();
  if (h) {
    std::string script = preamble + cmd_prefix + " \"" + path + "\"" + cmd_suffix + "\n";
    lammps_commands_string(h, script.c_str());
    if (!lammps_has_error(h) && !postamble.empty()) lammps_commands_string(h, postamble.c_str());
    lammps_close(h);
  }
  unlink(path.c_str());
}

}    // namespace lmpfuzz
