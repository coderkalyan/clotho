// Steady-state census, host side (see Census.h). Experiment only.

#include "Census.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <unordered_map>

#include "Printer.h"
#include "runtime/Runtime.h"

namespace clotho::ir::census {

namespace {

constexpr int kWindows = 2;

struct State {
    uint64_t                                         start[kWindows] = { 0, 0 };
    uint8_t                                          bits            = 0; // bit w: window w has started
    std::vector<uint64_t*>                           arrays;
    std::vector<uint32_t>                            sizes;
    std::vector<std::vector<uint64_t>>               snap[kWindows];
    uint64_t                                         snap_time[kWindows] = { 0, 0 };
    std::unordered_map<uintptr_t, uint8_t>           changed; // addr -> windows it changed in
    std::unordered_map<uint64_t, std::vector<void*>> addrs;   // site -> addresses it touched
    uint64_t                                         write_calls = 0;
    uint64_t                                         addr_calls  = 0;
};

State g;

} // namespace

void arm(uint64_t t1, uint64_t t2, std::vector<uint64_t*> arrays, std::vector<uint32_t> sizes) {
    g.start[0] = t1;
    g.start[1] = t2;
    g.arrays   = std::move(arrays);
    g.sizes    = std::move(sizes);
}

void step(void*) {
    const uint64_t now = rt_diag_now();
    for (int w = 0; w < kWindows; ++w) {
        if ((g.bits & (1u << w)) != 0 || now < g.start[w]) {
            continue;
        }
        g.bits |= static_cast<uint8_t>(1u << w);
        g.snap_time[w] = now;
        g.snap[w].resize(g.arrays.size());
        for (size_t o = 0; o < g.arrays.size(); ++o) {
            g.snap[w][o].assign(g.arrays[o], g.arrays[o] + g.sizes[o]);
        }
    }
}

namespace {

bool is_control(Inst::Tag t) {
    return t == Inst::Tag::Cond || t == Inst::Tag::Switch || t == Inst::Tag::Loop || t == Inst::Tag::SelectLazy;
}

struct Tally {
    uint64_t work = 0, inv = 0, fold = 0;
    void     add(uint64_t c, bool i, bool f) {
        work += c;
        inv += i ? c : 0;
        fold += f ? c : 0;
    }
};

void line(std::string& out, const char* name, const Tally& t) {
    char buf[256];
    std::snprintf(buf,
                  sizeof buf,
                  "  %-28s work %16" PRIu64 "  M1 %6.2f%%  M2 %6.2f%%\n",
                  name,
                  t.work,
                  t.work ? 100.0 * static_cast<double>(t.inv) / static_cast<double>(t.work) : 0.0,
                  t.work ? 100.0 * static_cast<double>(t.fold) / static_cast<double>(t.work) : 0.0);
    out += buf;
}

// The value bits of `bits` at `p` (little-endian bytes), as big-endian hex.
std::string hex_of(const void* p, uint32_t bits) {
    const auto* bytes = static_cast<const uint8_t*>(p);
    const uint32_t n  = (bits + 7) / 8;
    std::string    s;
    char           two[3];
    for (uint32_t k = n; k-- > 0;) {
        uint8_t v = bytes[k];
        if (k == n - 1 && bits % 8 != 0) {
            v &= static_cast<uint8_t>((1u << (bits % 8)) - 1);
        }
        std::snprintf(two, sizeof two, "%02x", v);
        s += two;
    }
    return s;
}

std::string window_report(const Map&                                               map,
                          int                                                      w,
                          std::string*                                             spec,
                          const std::function<const void*(const std::string&)>&    lookup) {
    const uint8_t bit = static_cast<uint8_t>(1u << w);
    const auto    addr_changed = [&](uint32_t owner, uint32_t slot) {
        const auto it = g.addrs.find(site_id(owner, slot));
        if (it == g.addrs.end()) {
            return false;
        }
        return std::ranges::any_of(it->second, [&](void* a) {
            const auto c = g.changed.find(reinterpret_cast<uintptr_t>(a));
            return c != g.changed.end() && (c->second & bit) != 0;
        });
    };

    Tally                                total;
    Tally                                by_class[4];
    Tally                                by_swap[2];
    Tally                                by_group[5]; // load, store, control, other value, other statement
    uint64_t                             hist[4] = {};
    uint64_t                             violations = 0, violation_execs = 0;
    std::map<std::string, Tally>         by_owner;
    std::map<std::string, uint64_t>      stmt_tags;
    std::vector<uint8_t>                 inv, fold;
    std::string                          sites;
    const bool                           dump_sites = std::getenv("CLOTHO_CENSUS_SITES") != nullptr;

    for (size_t bi_ = 0; bi_ < map.bodies.size(); ++bi_) {
        const Body& b = map.bodies[bi_];
        const uint64_t* fin  = g.arrays[b.owner];
        const uint64_t* snap = g.snap[w][b.owner].data();
        const size_t    n    = b.insts.size();
        const auto      cnt  = [&](size_t i) { return fin[b.base + 2 * i] - snap[b.base + 2 * i]; };
        const auto      chg  = [&](size_t i) { return fin[b.base + 2 * i + 1] - snap[b.base + 2 * i + 1]; };
        inv.assign(n, 1);
        fold.assign(n, 1);
        // Greatest fixpoint of a conjunction over operands, which is the only one when
        // the operand graph has no cycle.
        for (bool again = true; again;) {
            again = false;
            for (size_t i = 0; i < n; ++i) {
                const InstInfo& in = b.insts[i];
                const auto      deps_all = [&](const std::vector<uint8_t>& v) {
                    return std::ranges::all_of(in.deps, [&](uint32_t d) { return d < n && v[d] != 0; });
                };
                bool bi = false, bf = false;
                const bool counted = in.counted;
                switch (in.vk) {
                    case ValKind::LValue:
                        bi = deps_all(inv);
                        bf = deps_all(fold);
                        break;
                    case ValKind::Const:
                        bi = bf = true;
                        break;
                    case ValKind::Unprof:
                        break;
                    case ValKind::Prof:
                        bi = counted && chg(i) == 0;
                        if (in.is_load) {
                            bf = bi && !addr_changed(b.owner, b.base + 2 * static_cast<uint32_t>(i)) && deps_all(fold);
                        } else {
                            bf = in.pure && deps_all(fold);
                        }
                        break;
                    case ValKind::None:
                        if (in.is_store) {
                            bi = counted && chg(i) == 0;
                            bf = bi && !addr_changed(b.owner, b.base + 2 * static_cast<uint32_t>(i)) && deps_all(fold);
                        } else if (is_control(in.tag) || in.pure) {
                            bi = deps_all(inv);
                            bf = deps_all(fold);
                        }
                        break;
                }
                if ((bi ? 1 : 0) != inv[i] && !bi) {
                    inv[i] = 0;
                    again  = true;
                }
                if ((bf ? 1 : 0) != fold[i] && !bf) {
                    fold[i] = 0;
                    again   = true;
                }
            }
        }
        const std::string& owner = map.owners[b.owner].symbol;
        for (size_t i = 0; i < n; ++i) {
            const InstInfo& in = b.insts[i];
            if (!in.counted || in.vk == ValKind::LValue || in.vk == ValKind::Const) {
                continue;
            }
            const uint64_t c = cnt(i);
            if (c == 0) {
                continue;
            }
            const bool fi = inv[i] != 0, ff = fold[i] != 0;
            if (spec != nullptr && ff && in.is_store) {
                *spec += "store " + owner + " " + std::to_string(b.kind) + " " + std::to_string(b.ordinal) + " " +
                         std::to_string(i) + "\n";
            }
            if (spec != nullptr && ff && in.is_load && in.vk == ValKind::Prof) {
                std::string row = "load " + owner + " " + std::to_string(b.kind) + " " + std::to_string(b.ordinal) +
                                  " " + std::to_string(i) + " " + std::to_string(in.part_bits.size());
                bool ok = !in.part_bits.empty();
                for (size_t k = 0; k < in.part_bits.size() && ok; ++k) {
                    const void* const p =
                      lookup(value_global(static_cast<uint32_t>(bi_), static_cast<uint32_t>(i), k, in.part_bits[k]));
                    ok = p != nullptr && in.part_bits[k] != 0;
                    if (ok) {
                        row += " " + std::to_string(in.part_bits[k]) + " " + std::to_string(in.part_fp[k]) + " " +
                               hex_of(p, in.part_bits[k]);
                    }
                }
                if (ok) {
                    *spec += row + "\n";
                }
            }
            if (dump_sites) {
                char row[512];
                std::snprintf(row,
                              sizeof row,
                              "  site %s %s #%zu %s vk=%d exec=%" PRIu64 " chg=%" PRIu64 " addr_chg=%d inv=%d fold=%d\n",
                              owner.c_str(),
                              b.where.c_str(),
                              i,
                              tag_name(in.tag),
                              static_cast<int>(in.vk),
                              c,
                              chg(i),
                              (in.is_load || in.is_store) ? addr_changed(b.owner, b.base + 2 * static_cast<uint32_t>(i)) : -1,
                              fi,
                              ff);
                sites += row;
            }
            total.add(c, fi, ff);
            by_class[static_cast<int>(b.cls)].add(c, fi, ff);
            by_swap[b.swap ? 1 : 0].add(c, fi, ff);
            by_owner[owner].add(c, fi, ff);
            const int grp = in.is_load ? 0
                            : in.is_store ? 1
                            : is_control(in.tag) ? 2
                            : in.vk != ValKind::None ? 3
                                                     : 4;
            by_group[grp].add(c, fi, ff);
            if (grp == 4 && !in.pure) {
                stmt_tags[tag_name(in.tag)] += c;
            }
            if (in.vk == ValKind::Prof) {
                const uint64_t k = chg(i);
                hist[k == 0 ? 0 : k <= 10 ? 1 : k <= 1000 ? 2 : 3] += c;
                if (ff && k != 0) {
                    ++violations;
                    violation_execs += c;
                }
            }
        }
    }

    std::string out = sites;
    char        buf[512];
    std::snprintf(buf, sizeof buf, "window %d: from time %" PRIu64 "\n", w + 1, g.snap_time[w]);
    out += buf;
    line(out, "all bodies", total);
    static const char* const kClass[] = { "comb group member", "clocked process", "other process", "function" };
    for (int k = 0; k < 4; ++k) {
        line(out, kClass[k], by_class[k]);
    }
    line(out, "swappable bodies", by_swap[1]);
    line(out, "bodies not swappable", by_swap[0]);
    static const char* const kGroup[] = { "load", "store/nba", "branch", "other value op", "other statement" };
    for (int k = 0; k < 5; ++k) {
        line(out, kGroup[k], by_group[k]);
    }
    const uint64_t hs = hist[0] + hist[1] + hist[2] + hist[3];
    std::snprintf(buf,
                  sizeof buf,
                  "  value executions by changes at their site: 0 %.2f%%  1-10 %.2f%%  11-1000 %.2f%%  >1000 %.2f%%\n",
                  hs ? 100.0 * hist[0] / hs : 0.0,
                  hs ? 100.0 * hist[1] / hs : 0.0,
                  hs ? 100.0 * hist[2] / hs : 0.0,
                  hs ? 100.0 * hist[3] / hs : 0.0);
    out += buf;
    std::snprintf(buf,
                  sizeof buf,
                  "  self-check: %" PRIu64 " sites (%" PRIu64 " executions) folded yet changed\n",
                  violations,
                  violation_execs);
    out += buf;
    std::vector<std::pair<std::string, Tally>> owners(by_owner.begin(), by_owner.end());
    std::ranges::sort(owners, [](const auto& a, const auto& b) { return a.second.work > b.second.work; });
    out += "  owners by work:\n";
    for (size_t k = 0; k < owners.size(); ++k) {
        line(out, owners[k].first.c_str(), owners[k].second);
    }
    out += "  impure statements executed (not hooked as writes):\n";
    for (const auto& [name, c] : stmt_tags) {
        std::snprintf(buf, sizeof buf, "    %-24s %16" PRIu64 "\n", name.c_str(), c);
        out += buf;
    }
    return out;
}

} // namespace

std::string value_global(uint32_t body, uint32_t inst, size_t k, uint32_t bits) {
    return "census.v." + std::to_string(body) + "." + std::to_string(inst) + "." + std::to_string(k) + "." +
           std::to_string(bits);
}

std::string report(const Map& map, const std::function<const void*(const std::string&)>& lookup) {
    std::string out = "clotho-census 0\n";
    std::string spec;
    char        buf[256];
    std::snprintf(buf,
                  sizeof buf,
                  "write hook calls %" PRIu64 ", address hook calls %" PRIu64 ", addresses changed %zu, sites %zu\n",
                  g.write_calls,
                  g.addr_calls,
                  g.changed.size(),
                  g.addrs.size());
    out += buf;
    for (int w = 0; w < kWindows; ++w) {
        if ((g.bits & (1u << w)) == 0) {
            std::snprintf(buf, sizeof buf, "window %d: never started (from %" PRIu64 ")\n", w + 1, g.start[w]);
            out += buf;
            continue;
        }
        std::string* const spec_out = w == 0 && std::getenv("CLOTHO_CENSUS_SPEC") != nullptr ? &spec : nullptr;
        out += window_report(map, w, spec_out, lookup);
    }
    if (const char* const path = std::getenv("CLOTHO_CENSUS_SPEC"); path != nullptr) {
        if (std::FILE* const f = std::fopen(path, "wb")) {
            std::fwrite(spec.data(), 1, spec.size(), f);
            std::fclose(f);
        }
    }
    return out;
}

} // namespace clotho::ir::census

using clotho::ir::census::g;

extern "C" void clotho_census_write(void* addr) {
    ++g.write_calls;
    if (g.bits != 0) {
        g.changed[reinterpret_cast<uintptr_t>(addr)] |= g.bits;
    }
}

extern "C" void clotho_census_addr(uint64_t site, void* addr) {
    ++g.addr_calls;
    std::vector<void*>& v = g.addrs[site];
    if (std::ranges::find(v, addr) == v.end()) {
        v.push_back(addr);
    }
}

extern "C" void clotho_spec_fire(uint32_t key) {
    std::fprintf(stderr, "spec guard fired: key %u\n", key);
}
