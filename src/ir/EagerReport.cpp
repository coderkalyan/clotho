// describe_eager: the `--stat=eager` report (docs/design/eager-values.md). For
// each module unit, which values a combinational process stores that its readers
// need only on some paths. A report only: nothing here changes the design.

#include <cstdint>
#include <format>
#include <string>

#include "Design.h"
#include "EagerAnalysis.h"
#include "Ir.h"

namespace clotho::ir {
namespace {

struct Totals {
    uint32_t cond = 0, always = 0, unread = 0, clocked = 0, child = 0, other = 0;
};

void report_unit(const Design& design, uint32_t ui, const eager::Scope& scope, Totals& total, std::string& out) {
    using namespace eager;
    const Unit&      u  = design.units[ui];
    const UnitDemand d  = analyze_unit(design, ui, scope);
    const auto       n  = static_cast<uint32_t>(u.signals.size());
    const auto       np = static_cast<uint32_t>(u.processes.size());
    Totals           here;
    here.other = d.other;
    std::string lines;
    for (uint32_t h = 0; h < n; ++h) {
        if (d.tracked[h] == 0) {
            continue;
        }
        const UnitSignal& s = u.signals[h];
        if (d.cls[h] == kAlways) {
            ++here.always;
            continue;
        }
        if (d.cls[h] == kUnread) {
            ++here.unread;
            if (d.child_bound[h] == 0) {
                lines += std::format("eager:   unread {}  producer {} insts, loop={}\n",
                                     s.info.name,
                                     d.body[d.writers[h][0]].insts,
                                     d.body[d.writers[h][0]].has_loop ? 1 : 0);
            }
            continue;
        }
        bool     only_comb = true, chain = false;
        uint32_t terms = 0, sites = 0, procs = 0;
        for (const uint32_t k : d.readers[h]) {
            if (d.read_need(h, k) == kUnread) {
                continue;
            }
            ++procs;
            sites += d.body[k].loads.at(h);
            terms     = std::max(terms, static_cast<uint32_t>(d.body[k].need.at(h).terms.size()));
            only_comb = only_comb && d.comb[k] != 0;
            chain     = chain || d.process_need(k) == kCond;
        }
        if (d.child_bound[h] != 0) {
            ++here.child;
            lines += std::format("eager:   cond-child {}  sites {} in {} process(es), guard {} term(s)\n",
                                 s.info.name,
                                 sites,
                                 procs,
                                 terms);
            continue;
        }
        ++(only_comb ? here.cond : here.clocked);
        lines +=
          std::format("eager:   {} {}  producer {} insts, loop={}, sites {} in {} process(es), guard {} term(s), "
                      "chain={}\n",
                      only_comb ? "cond" : "cond-clocked",
                      s.info.name,
                      d.body[d.writers[h][0]].insts,
                      d.body[d.writers[h][0]].has_loop ? 1 : 0,
                      sites,
                      procs,
                      terms,
                      chain ? 1 : 0);
    }

    out += std::format("eager: unit {}: {} conditional, {} always, {} unread, {} clocked-conditional, {} child-bound "
                       "conditional, {} not analysed\n",
                       u.def_name,
                       here.cond,
                       here.always,
                       here.unread,
                       here.clocked,
                       here.child,
                       here.other);
    out += lines;
    total.cond += here.cond;
    total.always += here.always;
    total.unread += here.unread;
    total.clocked += here.clocked;
    total.child += here.child;
    total.other += here.other;
}

} // namespace

std::string describe_eager(const Design& design) {
    const eager::Scope scope = eager::scope_of(design);
    if (scope.dumps) {
        return "eager: not reported, the design dumps and a dump reads every signal\n";
    }
    std::string out;
    Totals      total;
    for (uint32_t ui = 0; ui < design.units.size(); ++ui) {
        if (design.units[ui].kind == UnitKind::Module && scope.is_vif[ui] == 0) {
            report_unit(design, ui, scope, total, out);
        }
    }
    out += std::format("eager: design: {} conditional, {} always, {} unread, {} clocked-conditional, {} child-bound "
                       "conditional, {} not analysed\n",
                       total.cond,
                       total.always,
                       total.unread,
                       total.clocked,
                       total.child,
                       total.other);
    return out;
}

} // namespace clotho::ir
