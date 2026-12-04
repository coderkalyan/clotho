#include "Feedback.h"

#include <algorithm>
#include <cassert>
#include <cinttypes>
#include <cstdio>

namespace clotho::ir::feedback {

namespace {

// The edges of the branch at `i`, or 0 when it is not counted.
uint32_t counted_edges(const Ir& ir, Index i) {
    const Inst::Payload& p = ir.payload(i);
    switch (ir.tag(i)) {
        case Inst::Tag::Cond:
            return ir.extra_data<Regions>(p.op_extra.extra).unlikely != 0 ? 0 : 2;
        case Inst::Tag::SelectLazy:
        case Inst::Tag::Loop:
            return 2;
        case Inst::Tag::Switch: {
            const auto     info    = ir.extra_data<SwitchInfo>(p.op_extra.extra);
            constexpr auto arm_len = sizeof(SwitchArm) / sizeof(uint32_t);
            return static_cast<uint32_t>(ir.region(info.arms).size() / arm_len) + 1;
        }
        default:
            return 0;
    }
}

BranchKind kind_of(Inst::Tag tag) {
    switch (tag) {
        case Inst::Tag::Cond:
            return BranchKind::Cond;
        case Inst::Tag::SelectLazy:
            return BranchKind::Select;
        case Inst::Tag::Loop:
            return BranchKind::Loop;
        case Inst::Tag::Switch:
            return BranchKind::Switch;
        default:
            assert(false && "only a counted branch has a kind");
            return BranchKind::Cond;
    }
}

const char* kind_name(BranchKind k) {
    switch (k) {
        case BranchKind::Cond:
            return "cond";
        case BranchKind::Select:
            return "select";
        case BranchKind::Loop:
            return "loop";
        case BranchKind::Switch:
            return "switch";
    }
    return "?";
}

void append_edge(std::string& out, const BranchSite& s, uint32_t e, uint64_t n) {
    char label[32];
    switch (s.kind) {
        case BranchKind::Cond:
        case BranchKind::Select:
            std::snprintf(label, sizeof(label), "%s", e == 0 ? "then" : "else");
            break;
        case BranchKind::Loop:
            std::snprintf(label, sizeof(label), "%s", e == 0 ? "continue" : "exit");
            break;
        case BranchKind::Switch:
            if (e + 1 == s.edges) {
                std::snprintf(label, sizeof(label), "default");
            } else {
                std::snprintf(label, sizeof(label), "arm%" PRIu32, e);
            }
            break;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), " %s %" PRIu64, label, n);
    out += buf;
}

} // namespace

std::vector<BranchSite> branch_sites(const Ir& ir) {
    std::vector<BranchSite> sites;
    uint32_t                next = 0;
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto     i     = static_cast<Index>(k);
        const uint32_t edges = counted_edges(ir, i);
        if (edges == 0) {
            continue;
        }
        sites.push_back(BranchSite{ .inst = i, .kind = kind_of(ir.tag(i)), .first = next, .edges = edges });
        next += edges;
    }
    return sites;
}

const BranchSite* find_site(std::span<const BranchSite> sites, Index inst) {
    const auto it = std::ranges::lower_bound(sites, inst, {}, &BranchSite::inst);
    return it != sites.end() && it->inst == inst ? &*it : nullptr;
}

std::string format_report(const Map& map, const Profile& profile) {
    assert(profile.counts.size() == map.owners.size() && "a profile is read for every owner");
    std::string out = "clotho-feedback 0\n";
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const Owner&                 owner  = map.owners[o];
        const std::vector<uint64_t>& counts = profile.counts[o];
        assert(counts.size() == owner.counters && "an owner's profile has one count per counter");
        out += "owner " + owner.symbol + "\n";
        for (const Body& body : owner.bodies) {
            const bool process = body.key.kind == BodyKey::Kind::Process;
            out += "  " + std::string(process ? "process " : "function ") + std::to_string(body.key.ordinal) + " " +
                   body.where + "\n";
            for (size_t s = 0; s < body.sites.size(); ++s) {
                const BranchSite& site = body.sites[s];
                out += "    " + body.site_where[s] + " " + kind_name(site.kind);
                for (uint32_t e = 0; e < site.edges; ++e) {
                    append_edge(out, site, e, counts[body.base + site.first + e]);
                }
                out += "\n";
            }
        }
    }
    return out;
}

} // namespace clotho::ir::feedback
