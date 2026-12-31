
#include "ir/llvm/DesignEmitter.h"

#include <atomic>
#include <cstdio>
#include <expected>
#include <mutex>
#include <optional>
#include <utility>

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/RuntimeLibcallInfo.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/CodeGen/MachineModuleInfo.h>
#include <llvm/CodeGen/Passes.h>
#include <llvm/CodeGen/TargetPassConfig.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Support/BLAKE3.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/PGOOptions.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/ThreadPool.h>
#include <llvm/Support/Threading.h>

#include "ir/BackendCheck.h"
#include "ir/BuildId.h"
#include "ir/Feedback.h"
#include "ir/NeverZ.h"
#include "ir/ObjectCache.h"
#include "ir/Verify.h"
#include "ir/llvm/RuntimeBitcode.h"

namespace clotho::ir {

namespace {

using namespace backend;

// Clamp unprovable pointer alignments to 8 bytes (minimum guaranteed floor) to avoid aligned-move #GP.
void clamp_unproven_align(llvm::Module& m) {
    const llvm::DataLayout& dl = m.getDataLayout();
    const llvm::Align       floor{ 8 };
    const auto              proven = [&](llvm::Value* ptr, llvm::Instruction* at,
                            llvm::Align claimed) {
        return llvm::getKnownAlignment(ptr, dl, at) >= claimed;
    };
    for (llvm::Function& f : m) {
        for (llvm::BasicBlock& bb : f) {
            for (llvm::Instruction& inst : bb) {
                if (auto* ld = llvm::dyn_cast<llvm::LoadInst>(&inst)) {
                    if (ld->getAlign() > floor &&
                        !proven(ld->getPointerOperand(), ld, ld->getAlign())) {
                        ld->setAlignment(floor);
                    }
                } else if (auto* st = llvm::dyn_cast<llvm::StoreInst>(&inst)) {
                    if (st->getAlign() > floor &&
                        !proven(st->getPointerOperand(), st, st->getAlign())) {
                        st->setAlignment(floor);
                    }
                } else if (auto* mi = llvm::dyn_cast<llvm::MemIntrinsic>(&inst)) {
                    const llvm::MaybeAlign dst = mi->getDestAlign();
                    if (dst && *dst > floor && !proven(mi->getRawDest(), mi, *dst)) {
                        mi->setDestAlignment(floor);
                    }
                    if (auto* mt = llvm::dyn_cast<llvm::MemTransferInst>(mi)) {
                        const llvm::MaybeAlign src = mt->getSourceAlign();
                        if (src && *src > floor && !proven(mt->getRawSource(), mt, *src)) {
                            mt->setSourceAlignment(floor);
                        }
                    }
                }
            }
        }
    }
}

// Clone constant-index GEPs per block so FastISel folds displacements into loads and stores.
struct RematAddressPass : llvm::PassInfoMixin<RematAddressPass> {
    llvm::PreservedAnalyses run(llvm::Function& f, llvm::FunctionAnalysisManager& /*fam*/) {
        llvm::SmallVector<llvm::GetElementPtrInst*, 32> geps;
        for (llvm::BasicBlock& bb : f) {
            for (llvm::Instruction& inst : bb) {
                if (auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(&inst); gep != nullptr && gep->hasAllConstantIndices()) {
                    geps.push_back(gep);
                }
            }
        }
        bool changed = false;
        for (llvm::GetElementPtrInst* gep : geps) {
            // Phi uses keep the original GEP.
            llvm::SmallVector<llvm::Use*, 8> outside;
            for (llvm::Use& use : gep->uses()) {
                auto* user = llvm::cast<llvm::Instruction>(use.getUser());
                if (user->getParent() != gep->getParent() && !llvm::isa<llvm::PHINode>(user)) {
                    outside.push_back(&use);
                }
            }
            llvm::SmallDenseMap<llvm::BasicBlock*, llvm::Instruction*, 4> copy;
            for (llvm::Use* use : outside) {
                llvm::BasicBlock* const bb = llvm::cast<llvm::Instruction>(use->getUser())->getParent();
                llvm::Instruction*&     c  = copy[bb];
                if (c == nullptr) {
                    c = gep->clone();
                    c->insertBefore(bb->getFirstInsertionPt());
                }
                use->set(c);
                changed = true;
            }
            if (gep->use_empty()) {
                gep->eraseFromParent();
            }
        }
        return changed ? llvm::PreservedAnalyses::none() : llvm::PreservedAnalyses::all();
    }
};

} // namespace

// CoroSplit is mandatory. Use `no-verify-fixpoint` for LLVM 23 single-iteration instcombine.
bool optimize_module(llvm::Module& m, bool o3) {
    // Run global DCE when runtime bitcode was linked to sweep dead container descriptors.
    const bool linked = link_runtime_bitcode(m);
    static const bool limits_set = [] {
        const auto& options = llvm::cl::getRegisteredOptions();
        for (const char* name : { "memssa-check-limit", "earlycse-mssa-optimization-cap", "memdep-block-scan-limit",
                                  "memdep-block-number-limit" }) {
            const auto it = options.find(name);
            if (it == options.end() || it->second->addOccurrence(0, name, "100000")) {
                llvm::errs() << "llvm backend: cannot set the LLVM option '" << name << "'\n";
                return false;
            }
        }
        return true;
    }();
    if (!limits_set) {
        return false;
    }

    llvm::PassBuilder         pb;
    llvm::LoopAnalysisManager     lam;
    llvm::FunctionAnalysisManager fam;
    llvm::CGSCCAnalysisManager    cgam;
    llvm::ModuleAnalysisManager   mam;
    pb.registerModuleAnalyses(mam);
    pb.registerCGSCCAnalyses(cgam);
    pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam);
    pb.crossRegisterProxies(lam, fam, cgam, mam);

    llvm::ModulePassManager mpm;
    if (o3) {
        mpm = pb.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O3);
    }
    else {
        if (auto err = pb.parsePassPipeline(mpm,
                                            std::string("coro-early,"
                                            "cgscc(inline,function(sroa,early-cse<memssa>,simplifycfg,instcombine<no-verify-fixpoint>),coro-split),"
                                            "function(simplifycfg,instcombine<no-verify-fixpoint>,gvn,dce),"
                                            "coro-cleanup") + (linked ? ",globaldce" : ""))) {
            llvm::errs() << "llvm backend: bad coroutine pipeline: " << llvm::toString(std::move(err)) << "\n";
            return false;
        }
        mpm.addPass(llvm::createModuleToFunctionPassAdaptor(RematAddressPass()));
    }
    mpm.run(m, mam);
    return true;
}

// What select_codegen last set LLVM's options for.
static std::optional<CodegenSpec> selected_codegen;

bool select_codegen(const CodegenSpec& spec) {
    // LLVM's regalloc flags are process-global; do not overlap baseline and O3 compiles in one process.
    static constexpr std::pair<llvm::StringLiteral, llvm::StringLiteral> kBaseline[] = {
        { "optimize-regalloc", "true" },
        { "enable-misched", "false" },
        { "disable-machine-licm", "true" },
        { "disable-copyprop", "true" },
    };
    const auto& options = llvm::cl::getRegisteredOptions();
    const auto  set     = [&](llvm::StringRef name, llvm::StringRef value, bool on) {
        const auto it = options.find(name);
        if (it == options.end()) {
            llvm::errs() << "llvm backend: this LLVM has no code generation option '" << name << "'\n";
            return false;
        }
        llvm::cl::Option* const option = it->second;
        option->reset();
        if (on && option->addOccurrence(0, name, value)) {
            llvm::errs() << "llvm backend: cannot set code generation option '" << name << "' to " << value << "\n";
            return false;
        }
        return true;
    };
    for (const auto& [name, value] : kBaseline) {
        if (!set(name, value, !spec.o3)) {
            return false;
        }
    }
    if (!set("enable-ext-tsp-block-placement", "true", spec.profiled)) {
        return false;
    }
    selected_codegen = spec;
    return true;
}

llvm::Expected<llvm::orc::JITTargetMachineBuilder> host_target() {
    static std::once_flag once;
    std::call_once(once, [] {
        llvm::InitializeNativeTarget();
        llvm::InitializeNativeTargetAsmPrinter();
    });
    return llvm::orc::JITTargetMachineBuilder::detectHost();
}

CodegenSpec codegen_spec(const llvm::orc::JITTargetMachineBuilder& target,
                         CodegenSpec::Link                         link,
                         const SimulationConfig&                   config) {
    llvm::Triple triple = target.getTargetTriple();
#if defined(__APPLE__)
    if (link == CodegenSpec::Link::Executable) {
        const unsigned min = __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__;
        triple.setOSName("macosx" + std::to_string(min / 10000) + "." + std::to_string(min / 100 % 100));
    }
#endif
    return { .triple   = triple.str(),
             .cpu      = target.getCPU(),
             .features = target.getFeatures().getString(),
             .link     = link,
             .o3       = config.o3,
             .profiled = !config.feedback_use.empty() };
}

static llvm::CodeGenOptLevel codegen_level(const CodegenSpec& spec) {
    return spec.o3 ? llvm::CodeGenOptLevel::Aggressive : llvm::CodeGenOptLevel::None;
}

llvm::orc::JITTargetMachineBuilder jit_machine_builder(const CodegenSpec& spec) {
    llvm::orc::JITTargetMachineBuilder builder{ llvm::Triple(spec.triple) };
    builder.setCPU(spec.cpu);
    builder.setFeatures(spec.features);
    builder.setCodeGenOptLevel(codegen_level(spec));
    switch (spec.link) {
        case CodegenSpec::Link::JitLink:
            builder.setRelocationModel(llvm::Reloc::PIC_);
            builder.setCodeModel(llvm::CodeModel::Small);
            break;
        case CodegenSpec::Link::RuntimeDyld:
            // LLVM's defaults for a JIT.
            break;
        case CodegenSpec::Link::Executable:
            llvm_unreachable("a JIT links the objects");
    }
    return builder;
}

llvm::Expected<std::unique_ptr<llvm::TargetMachine>> target_machine(const CodegenSpec& spec) {
    if (spec.link != CodegenSpec::Link::Executable) {
        return jit_machine_builder(spec).createTargetMachine();
    }
    // Not through JITTargetMachineBuilder: it sets options for a JIT, such as emulated
    // thread-local storage, and on x86-64 its large code model does not link on macOS.
    const llvm::Triple triple(spec.triple);
    std::string        error;
    const auto*        llvm_target = llvm::TargetRegistry::lookupTarget(triple, error);
    if (llvm_target == nullptr) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), error);
    }
    std::unique_ptr<llvm::TargetMachine> tm(llvm_target->createTargetMachine(
      triple, spec.cpu, spec.features, llvm::TargetOptions(), llvm::Reloc::PIC_, std::nullopt, codegen_level(spec)));
    if (tm == nullptr) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), "cannot generate code for " + spec.triple);
    }
    return tm;
}

namespace {

// The facts of `m`, with the types of its variables set to what they say about z.
DesignFacts storage_facts(Module& m, const SimulationConfig& config) {
    DesignFacts facts = analyze(m, AnalyzeOptions{ .value_bits = config.xz_audit });
    mark_never_z(m, facts, config.z_elision);
    return facts;
}

// The profile the file at `path` holds (--feedback-use).
std::expected<feedback::SavedProfile, BackendError> read_saved_profile(const std::string& path) {
    const auto refused = [](std::string why) {
        return std::unexpected(BackendError{ ErrorReason::Invocation, E(13), std::move(why) });
    };
    std::FILE* const f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return refused("--feedback-use: cannot read '" + path + "'");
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
        return refused("--feedback-use: '" + path + "', " + error);
    }
    return std::move(*saved);
}

} // namespace

BuiltDesign build_modules_unoptimized(Module&                    m,
                                      llvm::LLVMContext&         ctx,
                                      const llvm::TargetMachine& target,
                                      const SimulationConfig&    config,
                                      const LocResolver&         resolve) {
    assert_well_typed(m, resolve);

    auto root = std::make_unique<llvm::Module>("clotho.root", ctx);

    // Pin triple and DataLayout before emitting any IR; unit modules copy root's.
    root->setTargetTriple(target.getTargetTriple());
    root->setDataLayout(target.createDataLayout());

    std::optional<VcdPlan> vcd = plan_vcd(m);
    if (const auto refusal = check_backend(m, vcd)) {
        report_backend_error(*refusal, resolve);
        return {};
    }
    feedback::SavedProfile saved_profile;
    if (!config.feedback_use.empty()) {
        auto read = read_saved_profile(config.feedback_use);
        if (!read) {
            report_backend_error(read.error(), resolve);
            return {};
        }
        saved_profile = std::move(*read);
    }

    BuiltDesign built;
    {
        DesignEmitter be(
          m, storage_facts(m, config), ctx, *root, config, resolve, std::move(vcd), std::move(saved_profile));
        be.run();
        // A build must not go on past a mismatch.
        if (const auto& mismatch = be.mismatch()) {
            report_backend_error(
              BackendError{ ErrorReason::Internal, internal_error_code, mismatch->message, mismatch->span }, resolve);
            std::abort();
        }
        built.modules         = be.take_unit_modules();
        built.feedback        = be.take_feedback();
        built.swap_entries    = be.take_swap_entries();
        built.runtime_symbols = be.runtime_symbols();
        built.stability       = be.take_stability();
    }
    built.modules.insert(built.modules.begin(), std::move(root));

    for (const auto& mod : built.modules) {
        clamp_unproven_align(*mod);
    }

    for (const auto& mod : built.modules) {
        if (llvm::verifyModule(*mod, &llvm::errs())) {
            return {};
        }
        assert_static_allocas(*mod);
    }
    return built;
}

void assert_static_allocas(const llvm::Module& m) {
    bool static_only = true;
    for (const llvm::Function& fn : m) {
        for (const llvm::Instruction& inst : llvm::instructions(fn)) {
            const auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst);
            if (slot != nullptr && !slot->isStaticAlloca()) {
                llvm::errs() << "llvm backend: function '" << fn.getName()
                             << "' allocates stack outside its entry block or of run-time size:" << inst << '\n';
                static_only = false;
            }
        }
    }
    assert(static_only && "every alloca of generated code is static (BodyEmitter::entry_alloca)");
}

BuiltDesign build_modules(Module&                    m,
                          llvm::LLVMContext&         ctx,
                          const llvm::TargetMachine& target,
                          const SimulationConfig&    config,
                          const LocResolver&         resolve) {
    auto built = build_modules_unoptimized(m, ctx, target, config, resolve);
    if (built.modules.empty()) {
        return {};
    }
    if (!config.lower_coro) {
        return built;
    }
    for (const auto& mod : built.modules) {
        if (!optimize_module(*mod, config.o3)) {
            return {};
        }
        if (llvm::verifyModule(*mod, &llvm::errs())) {
            return {};
        }
    }
    return built;
}

// Single-threaded read-only traversal of the shared LLVMContext.
static std::vector<ModuleBitcode> serialize_modules(BuiltDesign& built) {
    std::vector<ModuleBitcode> bitcode(built.modules.size());
    for (size_t i = 0; i < built.modules.size(); ++i) {
        llvm::raw_svector_ostream bits(bitcode[i].bytes);
        llvm::WriteBitcodeToFile(*built.modules[i], bits);
        bitcode[i].name = built.modules[i]->getModuleIdentifier();
    }
    built.modules.clear();
    return bitcode;
}

static bool reload_modules(BuiltDesign& built, llvm::LLVMContext* shared,
                           std::vector<std::unique_ptr<llvm::LLVMContext>>& owned,
                           std::vector<std::unique_ptr<llvm::Module>>&      out) {
    const std::vector<ModuleBitcode> bitcode = serialize_modules(built);
    for (const ModuleBitcode& unit : bitcode) {
        const llvm::MemoryBufferRef buf(llvm::StringRef(unit.bytes.data(), unit.bytes.size()), unit.name);
        llvm::LLVMContext*          ctx = shared;
        if (ctx == nullptr) {
            ctx = owned.emplace_back(std::make_unique<llvm::LLVMContext>()).get();
        }
        auto parsed = llvm::parseBitcodeFile(buf, *ctx);
        if (!parsed) {
            llvm::errs() << "llvm backend: module reload failed: " << llvm::toString(parsed.takeError()) << "\n";
            return false;
        }
        out.push_back(std::move(*parsed));
    }
    return true;
}

// ELF linkers take what follows `@` in a symbol's name for a version, so they would make one
// symbol of two whose names differ only there. An escaped identifier or the value of a string
// parameter can bring one in.
static void escape_symbol_versions(llvm::Module& module) {
    std::vector<std::pair<llvm::GlobalValue*, std::string>> renamed;
    for (llvm::GlobalValue& value : module.global_values()) {
        const llvm::StringRef name = value.getName();
        if (name.find_first_of("@%") == llvm::StringRef::npos) {
            continue;
        }
        std::string escaped;
        for (const char c : name) {
            escaped += c == '@' ? "%40" : c == '%' ? "%25" : std::string(1, c);
        }
        renamed.emplace_back(&value, std::move(escaped));
    }
    // All are free first: one name can be the escaped form of another.
    for (const auto& [value, name] : renamed) {
        value->setName("");
    }
    for (const auto& [value, name] : renamed) {
        value->setName(name);
        assert(value->getName() == name && "different names have different escaped names");
    }
}

llvm::Expected<llvm::SmallVector<char, 0>> compile_object(llvm::Module& module, const CodegenSpec& spec) {
    assert(selected_codegen == spec && "select_codegen was called for this spec");
    if (!optimize_module(module, spec.o3)) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), "optimize failed");
    }
    if (llvm::verifyModule(module, &llvm::errs())) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), "failed verification after optimize");
    }
    if (spec.link == CodegenSpec::Link::Executable && llvm::Triple(spec.triple).isOSBinFormatELF()) {
        escape_symbol_versions(module);
    }
    auto tm = target_machine(spec);
    if (!tm) {
        return tm.takeError();
    }
    return generate_object(module, **tm);
}

// compile_object, from bitcode and in a context of its own.
static llvm::Expected<llvm::SmallVector<char, 0>> compile_bitcode(const ModuleBitcode& unit, const CodegenSpec& spec) {
    llvm::LLVMContext           ctx;
    const llvm::MemoryBufferRef buf(llvm::StringRef(unit.bytes.data(), unit.bytes.size()), unit.name);
    auto                        parsed = llvm::parseBitcodeFile(buf, ctx);
    if (!parsed) {
        return parsed.takeError();
    }
    return compile_object(**parsed, spec);
}

// The key of the object that compile_bitcode makes of `unit` for `spec`: a digest of
// everything that decides it. `build` is build_id(), which covers the rest of the code that
// runs and the runtime bitcode it links in.
static ObjectCache::Key object_key(const ModuleBitcode& unit, const CodegenSpec& spec, llvm::StringRef build) {
    // Names every field, so that one added to CodegenSpec does not compile until it is here.
    const auto& [triple, cpu, features, link, o3, profiled] = spec;

    llvm::BLAKE3 hash;
    const auto   add = [&](llvm::StringRef part) {
        // The length keeps two lists of parts apart that are the same when joined.
        const uint64_t size = part.size();
        hash.update(llvm::ArrayRef<uint8_t>(reinterpret_cast<const uint8_t*>(&size), sizeof(size)));
        hash.update(part);
    };
    add(build);
    add(triple);
    add(cpu);
    add(features);
    const char options[] = { static_cast<char>(link), static_cast<char>(o3), static_cast<char>(profiled) };
    add(llvm::StringRef(options, sizeof(options)));
    add(unit.name);
    add(llvm::StringRef(unit.bytes.data(), unit.bytes.size()));
    return hash.final<32>();
}

llvm::Error compile_modules(BuiltDesign&                       built,
                            std::unique_ptr<llvm::LLVMContext> build_ctx,
                            const SimulationConfig&            config,
                            const CodegenSpec&                 spec,
                            ObjectConsumer                     consume,
                            std::vector<ModuleBitcode>*        keep) {
    if (!select_codegen(spec)) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), "cannot set up LLVM's code generation");
    }
    const bool stat = stat_on(config.stats, Stat::Parallel);

    const auto                       t_serialize = std::chrono::steady_clock::now();
    std::vector<ModuleBitcode>       bitcode     = serialize_modules(built);
    build_ctx.reset();
    if (stat) {
        fprintf(stderr, "PARALLEL_STAT serialize: %.1f ms\n", ms_since(t_serialize));
    }

    const ObjectCache* const cache = config.object_cache.get();
    const std::string        build = cache != nullptr ? build_id() : "";
    assert((cache == nullptr || !build.empty()) && "a cache needs a build ID to tell other builds' objects apart");
    std::atomic<size_t> found = 0;

    const auto          t_parallel = std::chrono::steady_clock::now();
    std::vector<double> stat_ms(stat ? bitcode.size() : 0);
    std::mutex          err_mu;
    std::string         first_err;
    std::atomic<bool>   failed = false;
    const auto          fail   = [&](std::string message) {
        const std::lock_guard<std::mutex> lock(err_mu);
        if (first_err.empty()) {
            first_err = std::move(message);
        }
        failed = true;
    };

    {
        llvm::DefaultThreadPool pool(llvm::hardware_concurrency(config.compile_jobs));
        for (size_t i = 0; i < bitcode.size(); ++i) {
            pool.async([&, i] {
                if (failed) {
                    return;
                }
                const auto t0     = std::chrono::steady_clock::now();
                const auto key    = cache != nullptr ? object_key(bitcode[i], spec, build) : ObjectCache::Key{};
                auto       cached = cache != nullptr ? cache->find(key) : std::nullopt;
                if (cached) {
                    ++found;
                }
                auto object = cached ? llvm::Expected<llvm::SmallVector<char, 0>>(std::move(*cached))
                                     : compile_bitcode(bitcode[i], spec);
                if (!object) {
                    fail("module '" + bitcode[i].name + "': " + llvm::toString(object.takeError()));
                    return;
                }
                if (cache != nullptr && !cached) {
                    cache->store(key, *object);
                }
                if (auto err = consume(i, bitcode[i].name, std::move(*object))) {
                    fail(llvm::toString(std::move(err)));
                    return;
                }
                if (stat) {
                    stat_ms[i] = ms_since(t0);
                }
            });
        }
        pool.wait();
    }
    if (cache != nullptr && found != bitcode.size()) {
        cache->prune();
    }

    if (stat) {
        if (cache != nullptr) {
            fprintf(stderr, "PARALLEL_STAT cache: %zu of %zu modules found\n", found.load(), bitcode.size());
        }
        fprintf(stderr, "PARALLEL_STAT parallel section wall: %.1f ms\n", ms_since(t_parallel));
        double sum = 0.0, max_ms = 0.0;
        size_t max_i = 0;
        for (size_t i = 0; i < stat_ms.size(); ++i) {
            sum += stat_ms[i];
            if (stat_ms[i] > max_ms) {
                max_ms = stat_ms[i];
                max_i  = i;
            }
        }
        fprintf(stderr,
                "PARALLEL_STAT modules=%zu jobs=%u sum_ms=%.1f max_ms=%.1f (module %zu) ceiling=%.2fx\n",
                stat_ms.size(),
                llvm::hardware_concurrency(config.compile_jobs).compute_thread_count(),
                sum,
                max_ms,
                max_i,
                sum / std::max(max_ms, 1e-6));
        for (size_t i = 0; i < stat_ms.size(); ++i) {
            fprintf(stderr, "  module %zu: %.1f ms (bitcode %zu B)\n", i, stat_ms[i], bitcode[i].bytes.size());
        }
    }
    if (!first_err.empty()) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), first_err);
    }
    if (keep != nullptr) {
        *keep = std::move(bitcode);
    }
    return llvm::Error::success();
}

SharedCodeCheck check_shared_code(Module& m, const LocResolver& resolve) {
    assert_well_typed(m, resolve);
    auto host = host_target();
    if (!host) {
        return { SharedCodeCheck::Outcome::Refused, "cannot detect host target" };
    }
    auto tm = host->createTargetMachine();
    if (!tm) {
        llvm::consumeError(tm.takeError());
        return { SharedCodeCheck::Outcome::Refused, "cannot create the target machine" };
    }
    llvm::LLVMContext ctx;
    llvm::Module      root("clotho.root", ctx);
    root.setTargetTriple((*tm)->getTargetTriple());
    root.setDataLayout((*tm)->createDataLayout());
    SimulationConfig config;
    config.verify_shared_code = true;
    std::optional<VcdPlan> vcd = plan_vcd(m);
    if (auto refusal = check_backend(m, vcd)) {
        return { SharedCodeCheck::Outcome::Refused, std::move(refusal->message) };
    }
    DesignEmitter be(m, storage_facts(m, config), ctx, root, config, resolve, std::move(vcd));
    be.run();
    if (const auto& mismatch = be.mismatch()) {
        std::string where;
        if (mismatch->span.valid() && resolve) {
            where = resolve(mismatch->span).where + ": ";
        }
        return { SharedCodeCheck::Outcome::Mismatch, where + "error: " + mismatch->message };
    }
    return {};
}

bool emit_llvm(Module&                 m,
               llvm::raw_ostream&      os,
               const SimulationConfig& config,
               Timings*                timings,
               const LocResolver&      resolve) {
    const auto t_llvm = std::chrono::steady_clock::now();
    auto       host   = host_target();
    if (!host) {
        llvm::errs() << "llvm backend: cannot detect host target: " << llvm::toString(host.takeError())
                     << "\n";
        return false;
    }
    auto tm = host->createTargetMachine();
    if (!tm) {
        llvm::errs() << "llvm backend: " << llvm::toString(tm.takeError()) << "\n";
        return false;
    }
    llvm::LLVMContext ctx;
    auto              built = build_modules(m, ctx, **tm, config, resolve);
    if (built.modules.empty()) {
        return false;
    }
    // Reload modules into a fresh context before linking so named state types are preserved.
    llvm::LLVMContext                               linked_ctx;
    std::vector<std::unique_ptr<llvm::LLVMContext>> no_owned;
    std::vector<std::unique_ptr<llvm::Module>>      reloaded;
    if (!reload_modules(built, &linked_ctx, no_owned, reloaded)) {
        return false;
    }
    std::unique_ptr<llvm::Module> root = std::move(reloaded.front());
    for (size_t i = 1; i < reloaded.size(); ++i) {
        llvm::Linker linker(*root);
        if (linker.linkInModule(std::move(reloaded[i]))) {
            return false;
        }
    }
    root->print(os, nullptr);
    if (timings != nullptr) {
        timings->llvm_ms += ms_since(t_llvm);
    }
    return true;
}

bool emit_llvm_modules(Module&                 m,
                       std::vector<ModuleIr>&  out,
                       const SimulationConfig& config,
                       const LocResolver&      resolve) {
    auto host = host_target();
    if (!host) {
        llvm::errs() << "llvm backend: cannot detect host target: " << llvm::toString(host.takeError())
                     << "\n";
        return false;
    }
    auto tm = host->createTargetMachine();
    if (!tm) {
        llvm::errs() << "llvm backend: " << llvm::toString(tm.takeError()) << "\n";
        return false;
    }
    llvm::LLVMContext ctx;
    auto              built = build_modules(m, ctx, **tm, config, resolve);
    if (built.modules.empty()) {
        return false;
    }
    std::vector<std::unique_ptr<llvm::LLVMContext>> owned;
    std::vector<std::unique_ptr<llvm::Module>>      reloaded;
    if (!reload_modules(built, nullptr, owned, reloaded)) {
        return false;
    }
    for (const auto& mod : reloaded) {
        ModuleIr& entry = out.emplace_back();
        entry.name      = mod->getModuleIdentifier();
        llvm::raw_string_ostream os(entry.ir);
        mod->print(os, nullptr);
    }
    return true;
}

llvm::Expected<llvm::SmallVector<char, 0>> generate_object(llvm::Module& module, llvm::TargetMachine& tm) {
    const bool baseline = tm.getOptLevel() == llvm::CodeGenOptLevel::None;
    if (baseline) {
        // Set IRUse with no profile file so SelectionDAGISel copies branch weights onto machine edges
        // for baseline block placement (LLVM 23). Recheck on LLVM upgrades.
        tm.setPGOOption(llvm::PGOOptions("", "", "", "", llvm::PGOOptions::IRUse));
    }
    llvm::SmallVector<char, 0> object;
    llvm::raw_svector_ostream  object_os(object);
    llvm::legacy::PassManager  pm;
    auto* const                mmi    = new llvm::MachineModuleInfoWrapperPass(&tm);
    llvm::TargetPassConfig*    config = tm.createPassConfig(pm);
    pm.add(config);
    pm.add(mmi);
    // Register libcall tables or i128 division crashes selection on Win64.
    const llvm::TargetOptions& options = tm.Options;
    pm.add(new llvm::TargetLibraryInfoWrapperPass(llvm::TargetLibraryInfoImpl(tm.getTargetTriple(), options.VecLib)));
    pm.add(new llvm::RuntimeLibraryInfoWrapper(tm.getTargetTriple(),
                                               options.ExceptionModel,
                                               options.FloatABIType,
                                               options.EABIVersion,
                                               options.MCOptions.ABIName,
                                               options.VecLib));
    if (baseline) {
        config->insertPass(&llvm::PrologEpilogCodeInserterID, &llvm::MachineBlockPlacementID);
    }
    if (config->addISelPasses()) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "cannot select instructions for " + tm.getTargetTriple().str());
    }
    config->addMachinePasses();
    config->setInitialized();
    if (tm.addAsmPrinter(pm, object_os, nullptr, llvm::CodeGenFileType::ObjectFile, mmi->getMMI().getContext())) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "target " + tm.getTargetTriple().str() + " cannot write an object file");
    }
    pm.add(llvm::createFreeMachineFunctionPass());
    pm.run(module);
    return object;
}

bool emit_objects(Module&                                   m,
                  const std::string&                        dir,
                  std::vector<std::string>&                 objects,
                  const llvm::orc::JITTargetMachineBuilder& target,
                  const SimulationConfig&                   config,
                  Timings*                                  timings,
                  const LocResolver&                        resolve) {
    assert(config.lower_coro && "an object needs the coroutines lowered");
    const auto t_llvm = std::chrono::steady_clock::now();
    const CodegenSpec spec   = codegen_spec(target, CodegenSpec::Link::Executable, config);
    auto layout = target_machine(spec);
    if (!layout) {
        llvm::errs() << "llvm backend: " << llvm::toString(layout.takeError()) << "\n";
        return false;
    }
    auto ctx   = std::make_unique<llvm::LLVMContext>();
    auto built = build_modules_unoptimized(m, *ctx, **layout, config, resolve);
    if (built.modules.empty()) {
        return false;
    }

    objects.clear();
    for (size_t i = 0; i < built.modules.size(); ++i) {
        llvm::SmallString<256> path(dir);
        llvm::sys::path::append(path, "design." + std::to_string(i) + ".o");
        objects.emplace_back(path);
    }
    const auto write = [&](size_t i, const std::string&, llvm::SmallVector<char, 0>&& object) -> llvm::Error {
        std::error_code      ec;
        llvm::raw_fd_ostream file(objects[i], ec, llvm::sys::fs::OF_None);
        if (ec) {
            return llvm::createStringError(ec, "cannot open '" + objects[i] + "': " + ec.message());
        }
        file.write(object.data(), object.size());
        file.close();
        if (file.has_error()) {
            ec = file.error();
            file.clear_error();
            return llvm::createStringError(ec, "cannot write '" + objects[i] + "': " + ec.message());
        }
        return llvm::Error::success();
    };
    if (auto err = compile_modules(built, std::move(ctx), config, spec, write)) {
        llvm::errs() << "llvm backend: " << llvm::toString(std::move(err)) << "\n";
        return false;
    }
    if (timings != nullptr) {
        timings->llvm_ms += ms_since(t_llvm);
    }
    return true;
}

} // namespace clotho::ir
