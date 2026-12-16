// lib/lepton: the Lepton expression library that the LEPTON package (pair/bond/angle/dihedral/fix
// ... lepton styles) uses to parse the user's energy expressions. The input is an expression
// string; the harness parses it (Lepton::Parser::parse), evaluates it with the variables LAMMPS
// binds (r, theta, phi, x, y, z, ...), optimizes and differentiates it with respect to r, and runs
// the compiled (bytecode) form, as the lepton styles do. Lepton::Exception is the library's error
// for invalid expressions and unbound variables; anything else escaping is a finding.
#include "Lepton.h"

#include <cstdint>
#include <map>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  std::string expr(reinterpret_cast<const char *>(data), size);
  static const std::map<std::string, double> vars = {
      {"r", 1.25}, {"theta", 1.9}, {"phi", 0.7}, {"x", 0.5}, {"y", -1.5}, {"z", 2.0},
      {"t", 3.0},  {"q", 1.0},     {"v", 0.25}};
  try {
    Lepton::ParsedExpression parsed = Lepton::Parser::parse(expr);
    try {
      parsed.evaluate(vars);
    } catch (Lepton::Exception &) {
    }
    Lepton::ParsedExpression opt = parsed.optimize(vars);
    Lepton::ParsedExpression deriv = parsed.differentiate("r").optimize();
    Lepton::CompiledExpression compiled = deriv.createCompiledExpression();
    for (const auto &name : compiled.getVariables()) {
      auto it = vars.find(name);
      compiled.getVariableReference(name) = it == vars.end() ? 1.0 : it->second;
    }
    compiled.evaluate();
    Lepton::ExpressionProgram program = opt.createProgram();
    try {
      program.evaluate(vars);
    } catch (Lepton::Exception &) {
    }
  } catch (Lepton::Exception &) {
  }
  return 0;
}
