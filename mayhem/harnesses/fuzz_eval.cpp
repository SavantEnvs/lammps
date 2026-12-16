// lammps_eval(): the equal-style variable/expression evaluator (src/variable.cpp: math, group,
// region, special and per-atom reduction functions, references to computes/fixes/variables).
// A fixed preamble builds a small system with variables, computes and fixes to reference; the
// input, up to its first NUL (the API takes a C string), is the expression.
#include "lmp_fuzz_common.h"

static const char *preamble = "units lj\n"
                              "atom_style atomic\n"
                              "lattice fcc 0.8442\n"
                              "region box block 0 3 0 3 0 3\n"
                              "create_box 2 box\n"
                              "create_atoms 1 box\n"
                              "mass * 1.0\n"
                              "group half id <= 50\n"
                              "region sub block 0 1 0 1 0 1\n"
                              "velocity all create 3.0 87287 loop geom\n"
                              "pair_style lj/cut 2.5\n"
                              "pair_coeff * * 1.0 1.0 2.5\n"
                              "variable a equal 2.5\n"
                              "variable s string hello\n"
                              "variable i index 1 2 3\n"
                              "variable p atom x*y\n"
                              "variable v vector [1,2,3]\n"
                              "compute t all temp\n"
                              "compute pe all pe/atom\n"
                              "compute ke all ke/atom\n"
                              "compute r all reduce sum c_pe c_ke\n"
                              "fix f all ave/atom 1 1 1 c_pe\n"
                              "fix nve all nve\n"
                              "thermo_style custom step temp pe c_r[1]\n"
                              "run 0\n";

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  std::string expr(reinterpret_cast<const char *>(data), size);
  void *h = lmpfuzz::open_lmp();
  if (!h) return 0;
  lammps_commands_string(h, preamble);
  if (!lammps_has_error(h)) lammps_eval(h, expr.c_str());
  lammps_close(h);
  return 0;
}
