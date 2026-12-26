// Branch feedback in the LLVM backend: where each owner's counters live and the increment a probe runs.

#include "ir/llvm/BodyEmitter.h"

#include <llvm/IR/MDBuilder.h>

namespace clotho::ir::backend {

static feedback::SavedProfile read_saved_profile(const std::string& path) {
    std::FILE* const f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        throw BackendError{ ErrorReason::Invocation, "--feedback-use: cannot read '" + path + "'" };
    }
    std::string text;
    char        buf[65536];
    size_t      n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        text.append(buf, n);
    }
    std::fclose(f);
    std::string                           error;
    std::optional<feedback::SavedProfile> saved = feedback::parse_profile(text, error);
    if (!saved) {
        throw BackendError{ ErrorReason::Invocation, "--feedback-use: '" + path + "', " + error };
    }
    return std::move(*saved);
}

void DesignEmitter::build_feedback() {
    const bool count =
      !config_.feedback_report.empty() || !config_.feedback_save.empty() || config_.tier_up_after.has_value();
    const bool use = !config_.feedback_use.empty();
    if (!count && !use) {
        return;
    }
    const feedback::SavedProfile saved = use ? read_saved_profile(config_.feedback_use) : feedback::SavedProfile{};
    feedback_.emplace(mod_,
                      tree_,
                      *queries_,
                      FeedbackPlan::Groups{ .members  = sched_state_.groups,
                                            .in_turn  = sched_state_.thunk_group,
                                            .ordinals = sched_state_.proc_sched_ord },
                      [&](SourceSpan span) {
                          // Only the report of a counted run shows them.
                          return !count ? std::string() : resolve_ ? resolve_(span).where : std::string("<unknown>");
                      });
    const feedback::Map& map = feedback_->map();
    if (use) {
        feedback::SavedWeights weights = feedback::weights_of(map, saved);
        std::fprintf(stderr,
                     "--feedback-use: %u bodies weighted, %u changed since the profile, %u not in it\n",
                     weights.used,
                     weights.stale,
                     weights.missing);
        profile_ = std::move(weights.weights);
    }
    if (!count) {
        return;
    }
    feedback_gvs_.reserve(map.owners.size());
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const feedback::Owner& owner = map.owners[o];
        auto* const            ty    = llvm::ArrayType::get(b_.getInt64Ty(), owner.counters);
        auto* const            gv    = new llvm::GlobalVariable(home_env(feedback_->instance(o))->llmod,
                                                                ty,
                                                                false,
                                                                llvm::GlobalValue::ExternalLinkage,
                                                                llvm::ConstantAggregateZero::get(ty),
                                                                owner.symbol);
        gv->setAlignment(llvm::Align(8));
        gv->setDSOLocal(true);
        assert(gv->getName() == owner.symbol && "an owner's symbol names nothing else");
        feedback_gvs_.push_back(gv);
    }
}

// One thread runs every process, so a plain increment counts exactly.
void BodyEmitter::emit_count(FeedbackPlan::Counter counter, const char* name) {
    llvm::Value* const slot = b_.CreateConstInBoundsGEP1_32(
      b_.getInt64Ty(), design_.sym(design_.feedback_gvs_[counter.owner]), counter.slot, name);
    b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), slot), b_.getInt64(1)), slot);
}

const FeedbackPlan::Place* BodyEmitter::feedback_place() const {
    return design_.feedback_ ? design_.feedback_->of(ir_) : nullptr;
}

const FeedbackPlan::Place* BodyEmitter::counted_place() const {
    return design_.feedback_gvs_.empty() ? nullptr : design_.feedback_->of(ir_);
}

void BodyEmitter::emit_group_count(uint32_t g) {
    if (design_.feedback_gvs_.empty()) {
        return;
    }
    if (const auto counter = design_.feedback_->group(g)) {
        emit_count(*counter, "fb.group");
    }
}

namespace {

constexpr uint32_t kIrSite = UINT32_MAX;

constexpr llvm::StringLiteral kSiteKind = "clotho.site";

} // namespace

// Names the branch for apply_profile: `!{!{owner symbol, kind, ordinal}, inst, seq}`, the first
// the body and `seq` the ordinal of a GenSite or kIrSite.
llvm::SmallVector<llvm::Metadata*, 4> BodyEmitter::site_name(const FeedbackPlan::Place& place,
                                                             uint32_t                   inst,
                                                             uint32_t                   seq) {
    const feedback::BodyKey& key = design_.feedback_->body(place).key;
    const auto               num = [&](uint32_t v) { return llvm::ConstantAsMetadata::get(b_.getInt32(v)); };
    llvm::MDNode* const      body =
      llvm::MDNode::get(ctx_,
                        { llvm::MDString::get(ctx_, design_.feedback_->map().owners[place.owner].symbol),
                          num(static_cast<uint32_t>(key.kind)),
                          num(key.ordinal) });
    return { body, num(inst), num(seq) };
}

void BodyEmitter::tag_site(llvm::Instruction* br, Index inst, std::span<const uint32_t> case_arms) {
    const FeedbackPlan::Place* const place = feedback_place();
    if (place == nullptr) {
        return;
    }
    llvm::SmallVector<llvm::Metadata*, 4> ops = site_name(*place, static_cast<uint32_t>(inst), kIrSite);
    if (!case_arms.empty()) {
        llvm::SmallVector<llvm::Metadata*, 16> arms;
        for (const uint32_t a : case_arms) {
            arms.push_back(llvm::ConstantAsMetadata::get(b_.getInt32(a)));
        }
        ops.push_back(llvm::MDNode::get(ctx_, arms));
    }
    br->setMetadata(kSiteKind, llvm::MDNode::get(ctx_, ops));
}

BodyEmitter::GenBranch BodyEmitter::gen_cond_br(llvm::Value*      cond,
                                        llvm::BasicBlock* taken,
                                        llvm::BasicBlock* other,
                                        llvm::MDNode*     fallback) {
    llvm::CondBrInst* const br = b_.CreateCondBr(cond, taken, other, fallback);
    GenBranch               g;
    if (gen_inst_ == kNoGenInst) {
        return g;
    }
    const uint32_t ordinal = gen_seq_++;
    const FeedbackPlan::Place* const place   = feedback_place();
    if (place != nullptr) {
        br->setMetadata(kSiteKind, llvm::MDNode::get(ctx_, site_name(*place, gen_inst_, ordinal)));
    }
    if (place != nullptr && !design_.feedback_gvs_.empty()) {
        const auto inst = static_cast<Index>(gen_inst_);
        g               = design_.feedback_->gen_site(*place, inst, ordinal, [&] { return loc_text(inst).where; });
    }
    return g;
}

void BodyEmitter::emit_gen_taken(const GenBranch& g) {
    if (g) {
        emit_count(*g, "fb.gen");
    }
}

void DesignEmitter::finalize_feedback() {
    for (size_t o = 0; o < feedback_gvs_.size(); ++o) {
        llvm::GlobalVariable* const old   = feedback_gvs_[o];
        const uint32_t              total = feedback_->map().owners[o].counters;
        if (llvm::cast<llvm::ArrayType>(old->getValueType())->getNumElements() == total) {
            continue;
        }
        // The GenSites lowering added sit past the layouts' counters; the array grows
        // to hold them, under the same symbol, which every other module names unsized.
        auto* const ty = llvm::ArrayType::get(b_.getInt64Ty(), total);
        auto* const gv = new llvm::GlobalVariable(
          *old->getParent(), ty, false, llvm::GlobalValue::ExternalLinkage, llvm::ConstantAggregateZero::get(ty));
        gv->takeName(old);
        gv->setAlignment(llvm::Align(8));
        gv->setDSOLocal(true);
        old->replaceAllUsesWith(gv);
        old->eraseFromParent();
        feedback_gvs_[o] = gv;
    }
}

const feedback::Probe* BodyEmitter::feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge) const {
    const FeedbackPlan::Place* const place = counted_place();
    return place == nullptr ? nullptr
                            : feedback::find_probe(design_.feedback_->body(*place).layout.probes, inst, kind, edge);
}

void BodyEmitter::emit_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge) {
    if (const feedback::Probe* const probe = feedback_probe(inst, kind, edge)) {
        const FeedbackPlan::Place& place = *counted_place();
        emit_count({ .owner = place.owner, .slot = design_.feedback_->body(place).base + probe->slot }, "fb");
    }
}

} // namespace clotho::ir::backend

namespace clotho::ir {

namespace {

llvm::MDNode* branch_weights(llvm::LLVMContext& ctx, std::span<const uint64_t> counts) {
    const uint64_t                 most  = counts.empty() ? 0 : *std::ranges::max_element(counts);
    const uint64_t                 scale = most / UINT32_MAX + 1;
    llvm::SmallVector<uint32_t, 4> weights;
    for (const uint64_t n : counts) {
        weights.push_back(static_cast<uint32_t>(n / scale));
    }
    return llvm::MDBuilder(ctx).createBranchWeights(weights);
}

uint32_t md_u32(const llvm::MDOperand& op) {
    return static_cast<uint32_t>(llvm::mdconst::extract<llvm::ConstantInt>(op)->getZExtValue());
}

} // namespace

void apply_profile(llvm::Module& m, const feedback::Weights& weights) {
    if (weights.bodies.empty()) {
        return;
    }
    llvm::LLVMContext& ctx  = m.getContext();
    const unsigned     kind = ctx.getMDKindID(backend::kSiteKind);
    const llvm::MDNode*          last_body = nullptr;
    const feedback::BodyWeights* bw        = nullptr;
    for (llvm::Function& f : m) {
        for (llvm::BasicBlock& bb : f) {
            llvm::Instruction* const term = bb.getTerminatorOrNull();
            const llvm::MDNode*      site = term != nullptr ? term->getMetadata(kind) : nullptr;
            if (site == nullptr) {
                continue;
            }
            const auto* body = llvm::cast<llvm::MDNode>(site->getOperand(0));
            if (body != last_body) {
                last_body         = body;
                const auto symbol = llvm::cast<llvm::MDString>(body->getOperand(0))->getString();
                const auto it     = weights.bodies.find(std::pair(
                  symbol.str(),
                  feedback::BodyKey{ .kind    = static_cast<feedback::BodyKey::Kind>(md_u32(body->getOperand(1))),
                                     .ordinal = md_u32(body->getOperand(2)) }));
                bw                = it != weights.bodies.end() ? &it->second : nullptr;
            }
            if (bw == nullptr) {
                continue;
            }
            const uint32_t inst = md_u32(site->getOperand(1));
            const uint32_t gen  = md_u32(site->getOperand(2));
            if (gen != backend::kIrSite) {
                if (const auto git = bw->gen.find(std::pair(inst, gen)); git != bw->gen.end()) {
                    term->setMetadata(llvm::LLVMContext::MD_prof, branch_weights(ctx, git->second));
                }
                continue;
            }
            const auto sit = bw->sites.find(inst);
            if (sit == bw->sites.end()) {
                continue;
            }
            const std::vector<uint64_t>& edges = sit->second;
            if (site->getNumOperands() < 4) {
                term->setMetadata(llvm::LLVMContext::MD_prof, branch_weights(ctx, edges));
                continue;
            }
            // A switch's successors are its default, then one per case value; an
            // arm's count is shared among the values that select it.
            const auto* const               arms = llvm::cast<llvm::MDNode>(site->getOperand(3));
            llvm::SmallVector<uint32_t, 16> values_of(edges.size(), 0);
            for (const llvm::MDOperand& a : arms->operands()) {
                ++values_of[md_u32(a)];
            }
            llvm::SmallVector<uint64_t, 16> counts{ edges.back() };
            for (const llvm::MDOperand& a : arms->operands()) {
                counts.push_back(edges[md_u32(a)] / values_of[md_u32(a)]);
            }
            term->setMetadata(llvm::LLVMContext::MD_prof, branch_weights(ctx, counts));
        }
    }
}

} // namespace clotho::ir
