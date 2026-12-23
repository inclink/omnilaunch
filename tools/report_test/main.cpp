#include "core/Report.hpp"
#include <cstdio>
int main(int, char** v) { report::Input in; in.root = std::string(v[1]) + "/"; in.folder = in.root + "Prisma HOME/Reportes"; in.now = std::atoll(v[2]);
    in.facts = {{"Prisma HOME", "1.5 (build 141)"}, {"Sistema", "22.5.0"}}; in.secrets = {"abcdef0123456789abcdef"}; if (v[3]) in.problems = {"Queda poco espacio en la micro SD: 0.4 GB"};
    const auto o = report::make(in); std::printf("%d %s\n", o.ok, o.path.c_str()); for (auto& p : o.problems) std::printf("  %s\n", p.c_str()); return !o.ok; }
