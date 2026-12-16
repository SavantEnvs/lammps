// lammps_commands_string()-style processing of an input script: src/input.cpp line parsing,
// quoting, continuation, "$x"/"${x}"/"$(...)" substitution, src/variable.cpp, the tokenizer and
// the argument parsers of the commands and styles below. The input is a script.
//
// LAMMPS commands can run programs (shell, python, plugin), stop the process (quit), read or
// write arbitrary files (include, read_*, write_*, dump, log, print/fix ... file) and loop
// forever (jump, next, label, if, run every). So every command must be on an allow-list: its
// command word, and for commands that take a style its style word, must be allow-listed, and
// file/loop keywords are rejected anywhere on the line.
//
// The check runs on the command AFTER variable substitution, because LAMMPS substitutes "$..."
// into the whole line before it splits out the command and its arguments (Input::parse), so a
// variable could otherwise supply a keyword ("print hi ${k} out" with k=file) or shift the style
// word (a multi-word value). The harness therefore splits the script into commands exactly like
// lammps_commands_string() (library.cpp: '\r' dropped, '&' continuation, """ here-docs), runs
// LAMMPS's own Input::substitute() on each, requires the result to be a substitution fixed point
// (so the substitution LAMMPS repeats inside Input::one() is the identity and LAMMPS parses exactly
// the text checked here), checks it, and hands the expanded text to lammps_command(). Non-ASCII
// bytes are rejected because Input::parse rewrites them (e.g. typographic quotes) before parsing.
#include "lmp_fuzz_common.h"

#include "exceptions.h"
#include "input.h"
#include "lammps.h"
#include "memory.h"
#include "tokenizer.h"
#include "utils.h"

#include <map>
#include <set>
#include <sstream>
#include <algorithm>
#include <vector>

static const std::set<std::string> plain_cmds = {
    "units",        "dimension",     "boundary",     "atom_style",    "atom_modify",
    "lattice",      "region",        "create_box",   "mass",          "velocity",
    "group",        "set",           "displace_atoms", "delete_atoms", "replicate",
    "change_box",   "reset_timestep", "timestep",    "neighbor",      "neigh_modify",
    "comm_modify",  "thermo",        "thermo_style", "thermo_modify", "pair_coeff",
    "pair_modify",  "bond_coeff",    "angle_coeff",  "dihedral_coeff", "improper_coeff",
    "special_bonds", "newton",     "uncompute",     "unfix",
    "clear",        "compute_modify", "fix_modify",  "create_bonds",  "delete_bonds",
    "region",       "displace_atoms", "min_style",   "run_style",     "kspace_style"};

// command -> index of its style word -> allowed styles
struct Styled {
  size_t idx;
  std::set<std::string> ok;
};
static const std::map<std::string, Styled> styled_cmds = {
    {"variable",
     {2, {"equal", "atom", "string", "index", "loop", "vector", "format", "internal", "delete",
          "uloop", "world", "universe", "timer"}}},
    {"create_atoms", {2, {"single", "random", "box", "region"}}},
    {"pair_style",
     {1, {"lj/cut", "lj/cut/coul/cut", "coul/cut", "soft", "morse", "zero", "born", "buck",
          "yukawa", "lj96/cut", "beck", "mie/cut", "gauss", "lj/smooth/linear", "hybrid",
          "hybrid/overlay", "lj/cut/coul/debye", "coul/debye", "born/coul/wolf", "lj/expand",
          "lj/smooth", "soft"}}},
    {"bond_style", {1, {"harmonic", "fene", "morse", "zero", "hybrid", "gromos", "quartic"}}},
    {"angle_style", {1, {"harmonic", "charmm", "cosine", "zero", "hybrid", "cosine/squared"}}},
    {"dihedral_style", {1, {"harmonic", "charmm", "opls", "multi/harmonic", "zero", "hybrid"}}},
    {"improper_style", {1, {"harmonic", "cvff", "umbrella", "zero", "hybrid"}}},
    {"fix",
     {3, {"nve", "nvt", "npt", "nph", "langevin", "setforce", "addforce", "aveforce",
          "wall/reflect", "wall/lj93", "enforce2d", "momentum", "spring", "recenter", "viscous",
          "temp/rescale", "temp/berendsen", "deform", "efield", "gravity", "store/state",
          "ave/atom", "vector", "move", "nve/limit", "lineforce", "planeforce", "heat",
          "spring/self", "box/relax", "press/berendsen", "dt/reset", "shake", "rattle"}}},
    {"compute",
     {3, {"temp", "pe", "ke", "pressure", "pe/atom", "ke/atom", "stress/atom", "reduce",
          "reduce/region", "com", "msd", "rdf", "coord/atom", "cluster/atom", "property/atom",
          "group/group", "gyration", "count/type", "centro/atom", "cna/atom", "displace/atom",
          "erotate/sphere", "temp/partial", "temp/region", "chunk/atom", "property/chunk",
          "com/chunk", "pair", "bond", "angle", "dihedral", "improper", "global/atom",
          "vacf", "heat/flux", "voronoi/atom", "orientorder/atom", "angmom/chunk"}}},
};

static const char *const banned_words[] = {"file",     "append", "every", "screen",
                                           "universe", "mesh",   "mol"};

// `cmd` is a complete, already substituted command. Tokens are split on whitespace only, so a
// quoted argument may span several tokens here: quotes are therefore rejected in the command and
// style positions (so the indices below are the ones LAMMPS uses), and a banned keyword is
// rejected wherever it appears inside any token, quoted or not.
static bool allowed_line(const std::string &cmd)
{
  std::istringstream in(cmd);
  std::vector<std::string> w;
  std::string tok;
  while (in >> tok) w.push_back(tok);
  if (w.empty()) return true;
  for (const auto &t : w) {
    bool quoted = t.find_first_of("\"'") != std::string::npos;
    for (const char *k : banned_words)
      if (t == k || (quoted && t.find(k) != std::string::npos)) return false;
  }
  auto has_quote = [&](size_t i) {
    return i < w.size() && w[i].find_first_of("\"'") != std::string::npos;
  };
  if (has_quote(0)) return false;
  if (plain_cmds.count(w[0])) return true;
  if (w[0] == "print") return true;    // file/append/screen/universe keywords rejected above
  if (w[0] == "run") {
    // run <N> with a literal N <= 1000 and nothing else: longer or looping runs are rejected
    if (w.size() != 2 || w[1].size() > 4) return false;
    for (char c : w[1])
      if (c < '0' || c > '9') return false;
    return std::stoi(w[1]) <= 1000;
  }
  auto it = styled_cmds.find(w[0]);
  if (it == styled_cmds.end()) return false;
  for (size_t i = 1; i <= it->second.idx; ++i)
    if (has_quote(i)) return false;
  if (w.size() <= it->second.idx) return true;    // too few args: LAMMPS reports the error
  return it->second.ok.count(w[it->second.idx]) > 0;
}

// Strip a '#' comment the way Input::parse does (quotes protect '#'). Returns false on an
// unmatched quote (LAMMPS would raise an error for it).
static bool strip_comment(std::string &s)
{
  size_t i = 0;
  while (i < s.size()) {
    char c = s[i];
    if (c == '#') {
      s.resize(i);
      return true;
    }
    size_t m;
    if (c == '\'') {
      if ((m = s.find('\'', i + 1)) == std::string::npos) return false;
      i = m + 1;
    } else if (c == '"') {
      if (s.compare(i, 3, "\"\"\"") == 0) {
        if ((m = s.find("\"\"\"", i + 3)) == std::string::npos) return false;
        i = m + 3;
      } else {
        if ((m = s.find('"', i + 1)) == std::string::npos) return false;
        i = m + 1;
      }
    } else
      ++i;
  }
  return true;
}

// Input::substitute() on a copy of `in`. Throws LAMMPS errors (e.g. an undefined variable).
static std::string substitute(LAMMPS_NS::LAMMPS *lmp, const std::string &in)
{
  int max = (int) in.size() + 1, max2 = 0;
  char *str = (char *) lmp->memory->smalloc(max, "fuzz:str");
  char *str2 = nullptr;
  memcpy(str, in.c_str(), max);
  std::string out;
  try {
    lmp->input->substitute(str, str2, max, max2, 0);
    out = str;
  } catch (...) {
    lmp->memory->sfree(str);
    lmp->memory->sfree(str2);
    throw;
  }
  lmp->memory->sfree(str);
  lmp->memory->sfree(str2);
  return out;
}

// Check and run one complete command. Returns false to stop processing the script.
static bool run_command(void *h, std::string cmd)
{
  auto *lmp = (LAMMPS_NS::LAMMPS *) h;
  if (!strip_comment(cmd)) return false;
  std::string expanded;
  try {
    expanded = substitute(lmp, cmd);
    // A fixed point: substituting again changes nothing, so neither does Input::one(). A '#'
    // produced by the substitution would be stripped as a comment by Input::parse: reject it.
    if (expanded.find('#') != std::string::npos || substitute(lmp, expanded) != expanded)
      return false;
  } catch (LAMMPS_NS::LAMMPSException &) {
    return false;    // LAMMPS's own error for this line (as Input::parse would raise it)
  }
  if (!allowed_line(expanded)) return false;
  lammps_command(h, expanded.c_str());
  return !lammps_has_error(h);
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  std::string script(reinterpret_cast<const char *>(data), size);
  for (unsigned char c : script)
    if (c == 0 || c >= 0x80) return -1;    // C strings only; no utf8_subst() rewriting
  void *h = lmpfuzz::open_lmp();
  if (!h) return 0;
  // Split into commands as lammps_commands_string() does (library.cpp).
  std::string buffer = script + '\n', cmd, line;
  bool append = false, triple = false;
  size_t cursor = 0;
  while (cursor < buffer.size()) {
    size_t start = cursor;
    cursor = buffer.find('\n', start);
    line = buffer.substr(start, cursor - start);
    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
    ++cursor;
    if (append || triple)
      cmd += line;
    else
      cmd = line;
    if (LAMMPS_NS::utils::strmatch(line, R"(""".*""")"))
      triple = false;
    else if (LAMMPS_NS::utils::strmatch(line, R"(""")"))
      triple = !triple;
    if (triple) cmd += '\n';
    if (!triple && LAMMPS_NS::utils::strmatch(cmd, "&$")) {
      append = true;
      cmd.back() = ' ';
    } else
      append = false;
    if (!append && !triple && !run_command(h, cmd)) break;
  }
  lammps_close(h);
  return 0;
}
