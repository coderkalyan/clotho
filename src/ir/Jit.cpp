#include "Jit.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <llvm/ExecutionEngine/JITEventListener.h>
#include <llvm/ExecutionEngine/Orc/AbsoluteSymbols.h>
#include <llvm/ExecutionEngine/Orc/CompileUtils.h>
#include <llvm/ExecutionEngine/Orc/Core.h>
#include <llvm/ExecutionEngine/Orc/ExecutionUtils.h>
#include <llvm/ExecutionEngine/Orc/IRCompileLayer.h>
#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/ExecutionEngine/Orc/MapperJITLinkMemoryManager.h>
#include <llvm/ExecutionEngine/Orc/MemoryMapper.h>
#include <llvm/ExecutionEngine/Orc/ObjectTransformLayer.h>
#include <llvm/ExecutionEngine/Orc/RTDyldObjectLinkingLayer.h>
#include <llvm/ExecutionEngine/Orc/SelfExecutorProcessControl.h>
#include <llvm/ExecutionEngine/Orc/Shared/ExecutorAddress.h>
#include <llvm/ExecutionEngine/Orc/TaskDispatch.h>
#include <llvm/ExecutionEngine/Orc/ThreadSafeModule.h>
#include <llvm/ExecutionEngine/SectionMemoryManager.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/CodeGen.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SmallVectorMemoryBuffer.h>
#include <llvm/Support/Threading.h>
#include <llvm/Support/raw_ostream.h>

#include "Census.h"
#include "LlvmBackend.h"
#include "CoffArm64.h"
#include "TierUp.h"
#include "runtime/Runtime.h"
#include "runtime/Gc.h"
#include "runtime/Coverage.h"
#include "runtime/Trace.h"
#include "runtime/svdpi.h"

#if defined(__MINGW32__)
// The 128-bit arithmetic helpers the backend emits for wide (>64-bit) operands.
// A dynamically linked host finds these through libgcc_s in the process symbol
// table, but the MinGW toolchain links libgcc statically -- and clotho's own
// native code never divides a 128-bit integer, so the objects defining them are
// not pulled in at all and there is nothing to export. Naming them here forces
// the link and gives the JIT something to bind to.
extern "C" {
__int128          __divti3(__int128, __int128);
__int128          __modti3(__int128, __int128);
unsigned __int128 __udivti3(unsigned __int128, unsigned __int128);
unsigned __int128 __umodti3(unsigned __int128, unsigned __int128);
}
#if defined(__x86_64__)
// libgcc's stack-probe helper, x86_64-only — AArch64 Windows has no such
// symbol. Declared here only to take its address; the calling convention is
// private to the compiler, so it is never called from C++.
extern "C" void ___chkstk_ms(void);
#endif
#endif

namespace clotho::ir {

namespace {

// ORC's compiler for the unit modules: generate_object, the code generation `build`
// runs, so `run` lays code out the same way. A target machine per module, as ORC's
// ConcurrentIRCompiler makes, lets modules compile concurrently.
class UnitCompiler final : public llvm::orc::IRCompileLayer::IRCompiler {
public:
    explicit UnitCompiler(llvm::orc::JITTargetMachineBuilder target)
      : IRCompiler(llvm::orc::irManglingOptionsFromTargetOptions(target.getOptions()))
      , target_(std::move(target)) {}

    llvm::Expected<std::unique_ptr<llvm::MemoryBuffer>> operator()(llvm::Module& m) override {
        auto tm = target_.createTargetMachine();
        if (!tm) {
            return tm.takeError();
        }
        auto object = generate_object(m, **tm);
        if (!object) {
            return object.takeError();
        }
        return std::make_unique<llvm::SmallVectorMemoryBuffer>(std::move(*object),
                                                               m.getModuleIdentifier() + "-jitted-objectbuffer",
                                                               /*RequiresNullTerminator=*/false);
    }

private:
    llvm::orc::JITTargetMachineBuilder target_;
};

// Write `text` to `path`, or say on stderr that `option`'s file cannot be opened.
void write_text(const std::string& text, const std::string& path, const char* option) {
    std::FILE* const f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) {
        std::fprintf(stderr, "%s: cannot open '%s'\n", option, path.c_str());
        return;
    }
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}

// Read every owner's counters out of the linked design after the run and write
// the report and the saved profile the config asks for (docs/design/feedback.md).
// A lookup that fails means the backend defined no array it promised, which is a
// bug, not a report to skip.
void write_feedback(llvm::orc::LLJIT& jit, const feedback::Map& map, const SimulationConfig& config) {
    std::vector<const uint64_t*> arrays;
    arrays.reserve(map.owners.size());
    for (const feedback::Owner& owner : map.owners) {
        auto addr = jit.lookup(owner.symbol);
        if (!addr) {
            llvm::errs() << "jit: feedback counters '" << owner.symbol << "': " << llvm::toString(addr.takeError())
                         << "\n";
            assert(false && "every owner's counter array is linked");
            return;
        }
        arrays.push_back(addr->toPtr<const uint64_t*>());
    }
    const feedback::Profile profile = feedback::read_profile(map, arrays);
    if (!config.feedback_report.empty()) {
        write_text(feedback::format_report(map, profile), config.feedback_report, "--feedback");
    }
    if (!config.feedback_save.empty()) {
        write_text(feedback::format_profile(map, profile), config.feedback_save, "--feedback-save");
    }
}

// Everything the host runs at a time-step boundary (rt_run_config::step_hook).
struct StepHooks {
    TierUp*             tier    = nullptr;
    stability::Sampler* sampler = nullptr;
    bool                census  = false; // experiment: the census snapshots its windows

    static void step(void* self) {
        const StepHooks& h = *static_cast<const StepHooks*>(self);
        if (h.census) {
            census::step(nullptr);
        }
        if (h.sampler != nullptr) {
            h.sampler->step(rt_diag_now());
        }
        if (h.tier != nullptr) {
            TierUp::step(h.tier);
        }
    }
};

// The sampler over `layout`, its state globals' addresses read from the table
// root exports (stability::kStatesSymbol); null, with the reason on errs(), when
// the table is missing, which means the backend did not define what it promised.
std::unique_ptr<stability::Sampler> make_sampler(llvm::orc::LLJIT&        jit,
                                                 const stability::Layout& layout,
                                                 const SimulationConfig&  config) {
    auto addr = jit.lookup(stability::kStatesSymbol);
    if (!addr) {
        llvm::errs() << "jit: " << stability::kStatesSymbol << ": " << llvm::toString(addr.takeError()) << "\n";
        return nullptr;
    }
    const auto* const           table = addr->toPtr<const uint8_t* const*>();
    std::vector<const uint8_t*> bases(table, table + layout.states.size());
    return std::make_unique<stability::Sampler>(layout, std::move(bases), config.stability_period);
}

} // namespace

#ifdef CLOTHO_EXTRA_ASSERTS
namespace {

TraceHook g_trace_hook;

} // namespace

void set_trace_hook(TraceHook hook) {
    g_trace_hook = std::move(hook);
}
#endif

int run_jit(const Module& m, Timings* timings, const SimulationConfig& config,
           std::span<const std::string_view> plusargs, const LocResolver& resolve) {
    // LLVM compile phase: build the module (IR gen + coroutine/opt passes), then
    // below, JIT codegen triggered by looking up clotho_main.
    const auto t_llvm = std::chrono::steady_clock::now();

    // The one target both halves agree on: build_modules lays every struct out
    // against its DataLayout, and the JIT generates code for it.
    auto jtmb = host_target();
    if (!jtmb) {
        llvm::errs() << "jit: " << llvm::toString(jtmb.takeError()) << "\n";
        return -1;
    }
    auto tm = jtmb->createTargetMachine();
    if (!tm) {
        llvm::errs() << "jit: " << llvm::toString(tm.takeError()) << "\n";
        return -1;
    }

    // Each run owns its context: the design modules are built into it, then
    // for_each_optimized_module moves each into a context of its own (a bitcode
    // round-trip) so unrelated modules can be optimized and codegen'd
    // concurrently: LLVMContext is not thread-safe, and ORC's ThreadSafeContext
    // lock serializes any modules that still share one (docs/design/module-split.md).
    auto ctx = std::make_unique<llvm::LLVMContext>();
    // The JIT needs runnable code: coroutine lowering is mandatory regardless
    // of what the caller's config says (lower_coro=false is an emit_llvm
    // inspection mode). Deferred (build_modules_unoptimized, not
    // build_modules) so optimize_module can run per module after that context
    // migration.
    SimulationConfig jit_config = config;
    jit_config.lower_coro       = true;
    const bool stat             = stat_on(config.stats, Stat::Parallel);
    auto       built            = build_modules_unoptimized(m, *ctx, **tm, jit_config, resolve);
    if (built.modules.empty()) {
        return -1; // build_modules_unoptimized already reported the reason.
    }
    if (stat) {
        fprintf(stderr, "PARALLEL_STAT build_modules_unoptimized: %.1f ms\n", ms_since(t_llvm));
    }

    const unsigned n_jobs = llvm::hardware_concurrency(config.compile_jobs).compute_thread_count();

    // Machine-code generation matches the IR pipeline: -O0 for baseline code (the
    // backend pipeline already did the cheap cleanup; FastISel trades code quality
    // for compile speed, the greedy allocator wins most of it back, block placement
    // lays out the hot path) and Aggressive in LLVM O3 mode.
    if (!select_codegen(config.o3, !config.feedback_use.empty())) {
        return -1;
    }
    jtmb->setCodeGenOptLevel(config.o3 ? llvm::CodeGenOptLevel::Aggressive
                                       : llvm::CodeGenOptLevel::None);
    // An optimized recompile within the run generates its code as LLVM O3 mode does
    // (docs/design/TIERING.md, "Swapping code").
    llvm::orc::JITTargetMachineBuilder swap_target = *jtmb;
    swap_target.setCodeGenOptLevel(llvm::CodeGenOptLevel::Aggressive);

    llvm::orc::LLJITBuilder builder;
    builder.setJITTargetMachineBuilder(std::move(*jtmb));

    // Every unit's code and data in one reservation. Generated code reaches the
    // globals of other units PC-relatively (Backend::sym marks them dso_local),
    // which needs all of them within 2 GiB of each other. The default memory
    // manager maps each unit separately, and under ASan's allocator those mappings
    // landed far apart and failed to link ("out of range of Delta32 fixup"). The
    // reservation is address space only. A design whose code and data outgrow it
    // gets a second reservation, which may land out of range and fail that way.
    // RTDyld targets (COFF) do not use this memory manager.
    constexpr size_t kJitReservationBytes = size_t{ 1 } << 30;
    auto             mem_mgr =
      llvm::orc::MapperJITLinkMemoryManager::CreateWithMapper<llvm::orc::InProcessMemoryMapper>(kJitReservationBytes);
    if (!mem_mgr) {
        llvm::errs() << "jit: " << llvm::toString(mem_mgr.takeError()) << "\n";
        return -1;
    }
    // ORC materializes the unit modules concurrently: each is migrated to its own
    // LLVMContext below (bitcode round-trip), so UnitCompiler (a fresh
    // TargetMachine per compile call) can dispatch per-module codegen onto the
    // thread pool when lookup("clotho_main") transitively pulls in every unit.
    auto epc = llvm::orc::SelfExecutorProcessControl::Create(
      nullptr, std::make_unique<llvm::orc::DynamicThreadPoolTaskDispatcher>(n_jobs), std::move(*mem_mgr));
    if (!epc) {
        llvm::errs() << "jit: " << llvm::toString(epc.takeError()) << "\n";
        return -1;
    }
    builder.setExecutorProcessControl(std::move(*epc));
    builder.setSupportConcurrentCompilation(true);
    builder.setCompileFunctionCreator([](llvm::orc::JITTargetMachineBuilder target)
                                        -> llvm::Expected<std::unique_ptr<llvm::orc::IRCompileLayer::IRCompiler>> {
        return std::make_unique<UnitCompiler>(std::move(target));
    });

    // Register the perf jitdump listener on the object-linking layer. The
    // default LLJIT layer is RTDyldObjectLinkingLayer; supply our own so we can
    // attach the listener. createPerfJITEventListener returns null unless LLVM
    // was built -DLLVM_USE_PERF=ON; skip registration (no symbols in perf) then.
    if (config.perf_jitdump) {
        builder.setObjectLinkingLayerCreator(
          [](llvm::orc::ExecutionSession& es)
            -> llvm::Expected<std::unique_ptr<llvm::orc::ObjectLayer>> {
              auto layer = std::make_unique<llvm::orc::RTDyldObjectLinkingLayer>(
                es, [](const llvm::MemoryBuffer&) {
                    return std::make_unique<llvm::SectionMemoryManager>();
                });
              if (auto* perf = llvm::JITEventListener::createPerfJITEventListener()) {
                  // Leaked deliberately: the listener must outlive the layer, and
                  // both live until process exit. LLVM offers no owning handle.
                  layer->registerJITEventListener(*perf);
              } else {
                  llvm::errs() << "jit: perf jitdump requested but this LLVM lacks "
                                  "perf support (LLVM_USE_PERF); no symbols emitted\n";
              }
              return layer;
          });
    }

    auto jit = builder.create();
    if (!jit) {
        llvm::errs() << "jit: " << llvm::toString(jit.takeError()) << "\n";
        return -1;
    }

    // Every object the JIT links, the design's and a --dpi-lib one alike, passes
    // through the transform layer. On Windows on Arm, LLVM 22's RuntimeDyld mislinks a
    // load at a nonzero offset from a symbol (see fix_coff_arm64_ldr_addends): every
    // design with an always_comb crashed on its seed table's late-handle load.
    if ((*jit)->getTargetTriple().isAArch64() && (*jit)->getTargetTriple().isOSBinFormatCOFF()) {
        (*jit)->getObjTransformLayer().setTransform(fix_coff_arm64_ldr_addends);
    }

    // Expose the native runtime to the JIT'd design as absolute symbols, mapped
    // directly to the host function addresses. The runtime is plain native code
    // statically linked into this process.
    auto&                jd = (*jit)->getMainJITDylib();
    llvm::orc::SymbolMap rt_syms;
    auto                 expose = [&](llvm::StringRef name, auto* fn) {
        rt_syms[(*jit)->mangleAndIntern(name)] = {
            llvm::orc::ExecutorAddr::fromPtr(fn),
            llvm::JITSymbolFlags::Exported | llvm::JITSymbolFlags::Callable,
        };
    };
    expose("rt_fwrite", &rt_fwrite);
    expose("rt_strobe_pend", &rt_strobe_pend);
    expose("rt_strobe_pop", &rt_strobe_pop);
    expose("rt_monitor_set", &rt_monitor_set);
    expose("rt_monitor_enable", &rt_monitor_enable);
    expose("rt_monitor_active_ramp", &rt_monitor_active_ramp);
    expose("rt_monitor_active_record", &rt_monitor_active_record);
    expose("rt_monitor_emit", &rt_monitor_emit);
    expose("rt_fopen_mcd", &rt_fopen_mcd);
    expose("rt_fopen_fd", &rt_fopen_fd);
    expose("rt_system", &rt_system);
    expose("rt_fclose", &rt_fclose);
    expose("rt_fgetc", &rt_fgetc);
    expose("rt_ungetc", &rt_ungetc);
    expose("rt_feof", &rt_feof);
    expose("rt_ftell", &rt_ftell);
    expose("rt_fseek", &rt_fseek);
    expose("rt_rewind", &rt_rewind);
    expose("rt_fgets", &rt_fgets);
    expose("rt_fgets_str", &rt_fgets_str);
    expose("rt_sformat", &rt_sformat);
    expose("rt_sformat_str", &rt_sformat_str);
    expose("rt_ferror", &rt_ferror);
    expose("rt_ferror_str", &rt_ferror_str);
    expose("rt_fscanf", &rt_fscanf);
    expose("rt_sscanf", &rt_sscanf);
    expose("rt_fread", &rt_fread);
    expose("rt_fread_assoc", &rt_fread_assoc);
    expose("rt_timeformat_init", &rt_timeformat_init);
    expose("rt_timeformat_set", &rt_timeformat_set);
    expose("rt_observed_case_violation", &rt_observed_case_violation);
    expose("rt_gen_cell_alloc", &rt_gen_cell_alloc);
    expose("rt_gen_cell_free", &rt_gen_cell_free);
    expose("rt_observed_flush", &rt_observed_flush);
    expose("rt_defer_report", &rt_defer_report);
    expose("rt_defer_flush_observed", &rt_defer_flush_observed);
    expose("rt_defer_flush_final", &rt_defer_flush_final);
    expose("rt_oscillation_abort", &rt_oscillation_abort);
    expose("rt_ring_overflow", &rt_ring_overflow);
    expose("rt_dpi_export_task_suspended", &rt_dpi_export_task_suspended);
    expose("rt_dpi_export_task_no_task_frame", &rt_dpi_export_task_no_task_frame);
    expose("rt_queue_assign_dynarr", &rt_queue_assign_dynarr);
    expose("rt_severity", &rt_severity);
    expose("rt_bounds_report", &rt_bounds_report);
    expose("rt_divzero_report", &rt_divzero_report);
    expose("rt_wide_sel", &rt_wide_sel);
    expose("rt_wide_ins", &rt_wide_ins);
    expose("rt_wide_mul", &rt_wide_mul);
    expose("rt_wide_udiv", &rt_wide_udiv);
    expose("rt_wide_sdiv", &rt_wide_sdiv);
    expose("rt_wide_umod", &rt_wide_umod);
    expose("rt_wide_smod", &rt_wide_smod);
    expose("rt_pow", &rt_pow);
    expose("rt_null_handle", &rt_null_handle);
    expose("rt_encoding_violation", &rt_encoding_violation);
    expose("rt_xz_audit_violation", &rt_xz_audit_violation);
    expose("rt_tagged_access", &rt_tagged_access);
    expose("rt_ref_check", &rt_ref_check);
    expose("rt_ref_names", &rt_ref_names);
    expose("rt_tagged_format_p", &rt_tagged_format_p);
    expose("rt_alloc_checked", &rt_alloc_checked);
    expose("rt_alloc_elems_checked", &rt_alloc_elems_checked);
    expose("rt_alloc_elems_size", &rt_alloc_elems_size);
    expose("rt_alloc_negative", &rt_alloc_negative);
    expose("rt_diag_now", &rt_diag_now);
    expose("rt_sim_run", &rt_sim_run);
    expose("rt_fflush", &rt_fflush);
    expose("rt_readmem", &rt_readmem);
    expose("rt_readmem_assoc", &rt_readmem_assoc);
    expose("rt_random", &rt_random);
    expose("rt_dist_uniform", &rt_dist_uniform);
    expose("rt_dist_normal", &rt_dist_normal);
    expose("rt_dist_exponential", &rt_dist_exponential);
    expose("rt_dist_poisson", &rt_dist_poisson);
    expose("rt_dist_chi_square", &rt_dist_chi_square);
    expose("rt_dist_t", &rt_dist_t);
    expose("rt_dist_erlang", &rt_dist_erlang);
    expose("rt_urandom_seed", &rt_urandom_seed);
    expose("rt_randc_next", &rt_randc_next);
    expose("rt_test_plusargs", &rt_test_plusargs);
    expose("rt_value_plusargs", &rt_value_plusargs);
    expose("rt_value_plusargs_str", &rt_value_plusargs_str);
    expose("rt_vcd_open", &rt_vcd_open);
    expose("rt_vcd_begin", &rt_vcd_begin);
    expose("rt_vcd_scope", &rt_vcd_scope);
    expose("rt_vcd_upscope", &rt_vcd_upscope);
    expose("rt_vcd_var", &rt_vcd_var);
    expose("rt_vcd_array", &rt_vcd_array);
    expose("rt_vcd_alias", &rt_vcd_alias);
    expose("rt_vcd_start", &rt_vcd_start);
    expose("rt_vcd_touch", &rt_vcd_touch);
    expose("rt_vcd_touch_range", &rt_vcd_touch_range);
    expose("rt_finish_coop", &rt_finish_coop);
    // rt_vcd_active is a data symbol (the VCD-active flag the JIT loads to gate
    // touch calls), so it is exposed without the Callable flag.
    rt_syms[(*jit)->mangleAndIntern("rt_vcd_active")] = {
        llvm::orc::ExecutorAddr::fromPtr(&rt_vcd_active),
        llvm::JITSymbolFlags::Exported,
    };
    // Likewise rt_finishing: the drain loop loads it after a resume to leave.
    rt_syms[(*jit)->mangleAndIntern("rt_finishing")] = {
        llvm::orc::ExecutorAddr::fromPtr(&rt_finishing),
        llvm::JITSymbolFlags::Exported,
    };
    // rt_intra_total is a data symbol too: generated code tests it inline to keep a plain
    // NBA behind the timed updates already released.
    rt_syms[(*jit)->mangleAndIntern("rt_intra_total")] = {
        llvm::orc::ExecutorAddr::fromPtr(&rt_intra_total),
        llvm::JITSymbolFlags::Exported,
    };
    expose("rt_vcd_flush", &rt_vcd_flush);
    expose("rt_vcd_off", &rt_vcd_off);
    expose("rt_vcd_on", &rt_vcd_on);
    expose("rt_vcd_all", &rt_vcd_all);
    expose("rt_vcd_dumpflush", &rt_vcd_dumpflush);
    expose("rt_vcd_limit", &rt_vcd_limit);
    expose("rt_vcd_close", &rt_vcd_close);
    expose("rt_alloc", &rt_alloc);
    expose("rt_free", &rt_free);
    // Garbage collection (LRM 8.4; docs/design/garbage-collection.md). Every
    // design's main calls rt_gc_init, and the allow-list is a property of the
    // runtime, not of one design's config.
    expose("rt_gc_init", &rt_gc_init);
    expose("rt_gc_shutdown", &rt_gc_shutdown);
    expose("rt_gc_mutator_current", &rt_gc_mutator_current);
    expose("rt_gc_alloc", &rt_gc_alloc);
    // The out-of-line half of the inlined bump-allocation fast path.
    expose("rt_gc_alloc_slow", &rt_gc_alloc_slow);
    // The write barrier's out-of-line half: generated code tests the owner's
    // OLD/LOGGED bits inline and names this on the taken edge only.
    expose("rt_gc_remember", &rt_gc_remember);
    expose("rt_gc_note_ref_store", &rt_gc_note_ref_store);
    expose("rt_gc_note_state_store", &rt_gc_note_state_store);
    expose("rt_gc_roots_add", &rt_gc_roots_add);
    expose("rt_gc_range_add", &rt_gc_range_add);
    expose("rt_gc_identity", &rt_gc_identity);
    expose("rt_gc_identity_object", &rt_gc_identity_object);
    expose("rt_gc_nba_words_add", &rt_gc_nba_words_add);
    expose("rt_gc_nba_container_add", &rt_gc_nba_container_add);
    expose("rt_gc_frame_link", &rt_gc_frame_link);
    expose("rt_gc_frame_unlink", &rt_gc_frame_unlink);
    // The cold half of the resume hook of a registered frame (rt_gc_frame, Gc.h).
    expose("rt_gc_frame_ran", &rt_gc_frame_ran);
    // The safepoint's SLOW half only. Generated code polls rt_gc_mutator::request
    // inline and names this on the taken edge alone (ir/llvm/GcEmit.cpp
    // emit_gc_safepoint), so rt_gc_safepoint itself is no longer reachable from a
    // JIT'd module -- it stays in the ABI for the runtime's own call sites and the
    // tests, which link against it directly (Gc.h:242-245).
    expose("rt_gc_safepoint_slow", &rt_gc_safepoint_slow);
    // Handle-bearing containers: a container's payload is malloc'd, so
    // neither root path finds the handles inside it and the container itself has
    // to be a root when its storage is one.
    expose("rt_gc_container_add", &rt_gc_container_add);
    expose("rt_gc_container_remove", &rt_gc_container_remove);
    // Functional coverage (LRM 19; docs/design/functional-coverage.md). Exposed
    // unconditionally, like the collector's: the allow-list is a property of the
    // runtime, and a design with no covergroup emits no reference to any of them.
    expose("rt_cover_init", &rt_cover_init);
    expose("rt_cover_new", &rt_cover_new);
    expose("rt_cover_ctx", &rt_cover_ctx);
    expose("rt_cover_first", &rt_cover_first);
    expose("rt_cover_next", &rt_cover_next);
    expose("rt_cover_hit", &rt_cover_hit);
    expose("rt_cover_start", &rt_cover_start);
    expose("rt_cover_start_point", &rt_cover_start_point);
    expose("rt_cover_set_inst_name", &rt_cover_set_inst_name);
    expose("rt_cover_inst_coverage", &rt_cover_inst_coverage);
    expose("rt_cover_inst_covered", &rt_cover_inst_covered);
    expose("rt_cover_inst_total", &rt_cover_inst_total);
    expose("rt_cover_point_coverage", &rt_cover_point_coverage);
    expose("rt_cover_point_covered", &rt_cover_point_covered);
    expose("rt_cover_point_total", &rt_cover_point_total);
    expose("rt_cover_type_coverage", &rt_cover_type_coverage);
    expose("rt_cover_type_covered", &rt_cover_type_covered);
    expose("rt_cover_type_total", &rt_cover_type_total);
    expose("rt_cover_type_point_coverage", &rt_cover_type_point_coverage);
    expose("rt_cover_type_point_covered", &rt_cover_type_point_covered);
    expose("rt_cover_type_point_total", &rt_cover_type_point_total);
    expose("rt_cover_opt_set", &rt_cover_opt_set);
    expose("rt_cover_opt_get", &rt_cover_opt_get);
    expose("rt_cover_opt_set_str", &rt_cover_opt_set_str);
    expose("rt_cover_opt_get_str", &rt_cover_opt_get_str);
    expose("rt_cover_design_coverage", &rt_cover_design_coverage);
    expose("rt_run_init", &rt_run_init);
    expose("rt_event_new", &rt_event_new);
    expose("rt_event_new_elem", &rt_event_new_elem);
    expose("rt_event_trig_id", &rt_event_trig_id);
    expose("rt_event_timer_new", &rt_event_timer_new);
    expose("rt_event_timer_take", &rt_event_timer_take);
    expose("rt_proc_alloc", &rt_proc_alloc);
    expose("rt_proc_mark_kill", &rt_proc_mark_kill);
    expose("rt_proc_complete", &rt_proc_complete);
    expose("rt_proc_adopt", &rt_proc_adopt);
    expose("rt_proc_thread_done", &rt_proc_thread_done);
    expose("rt_proc_obj_retain", &rt_proc_obj_retain);
    expose("rt_proc_obj_release", &rt_proc_obj_release);
    expose("rt_proc_await_self", &rt_proc_await_self);
    expose("rt_proc_randstate_get", &rt_proc_randstate_get);
    expose("rt_proc_randstate_set", &rt_proc_randstate_set);
    expose("rt_proc_randstate_bad", &rt_proc_randstate_bad);
    expose("rt_event_detach_register", &rt_event_detach_register);
    expose("rt_event_detach_fire", &rt_event_detach_fire);
    expose("rt_event_detach_ready", &rt_event_detach_ready);
    expose("rt_nba_arr_slot", &rt_nba_arr_slot);
    expose("rt_nba_arr_base", &rt_nba_arr_base);
    expose("rt_nba_arr_count", &rt_nba_arr_count);
    expose("rt_nba_arr_any", &rt_nba_arr_any);
    expose("rt_nba_arr_reset", &rt_nba_arr_reset);
    expose("rt_dynarr_new", &rt_dynarr_new);
    expose("rt_dynarr_new_copy", &rt_dynarr_new_copy);
    expose("rt_dynarr_delete", &rt_dynarr_delete);
    expose("rt_dynarr_assign", &rt_dynarr_assign);
    expose("rt_dynarr_assign_queue", &rt_dynarr_assign_queue);
    expose("rt_dynarr_move", &rt_dynarr_move);
    expose("rt_dynarr_reverse", &rt_dynarr_reverse);
    expose("rt_dynarr_sort", &rt_dynarr_sort);
    expose("rt_dynarr_shuffle", &rt_dynarr_shuffle);
    expose("rt_queue_push_back", &rt_queue_push_back);
    expose("rt_queue_grow", &rt_queue_grow);
    expose("rt_queue_drop_tail", &rt_queue_drop_tail);
    expose("rt_queue_push_front", &rt_queue_push_front);
    expose("rt_queue_pop_back", &rt_queue_pop_back);
    expose("rt_queue_pop_front", &rt_queue_pop_front);
    expose("rt_queue_insert", &rt_queue_insert);
    expose("rt_queue_delete_idx", &rt_queue_delete_idx);
    expose("rt_queue_delete_all", &rt_queue_delete_all);
    expose("rt_queue_assign", &rt_queue_assign);
    expose("rt_queue_append_range", &rt_queue_append_range);
    expose("rt_queue_move", &rt_queue_move);
    expose("rt_container_format_p", &rt_container_format_p);
    expose("rt_queue_reverse", &rt_queue_reverse);
    expose("rt_queue_sort", &rt_queue_sort);
    expose("rt_queue_shuffle", &rt_queue_shuffle);
    expose("rt_keybuf_begin", &rt_keybuf_begin);
    expose("rt_keybuf_append", &rt_keybuf_append);
    expose("rt_keybuf_span", &rt_keybuf_span);
    expose("rt_keybuf_end", &rt_keybuf_end);
    expose("rt_key_span_eq", &rt_key_span_eq);
    expose("rt_assoc_get_ptr", &rt_assoc_get_ptr);
    expose("rt_assoc_put_ptr", &rt_assoc_put_ptr);
    expose("rt_assoc_exists", &rt_assoc_exists);
    expose("rt_assoc_delete_key", &rt_assoc_delete_key);
    expose("rt_assoc_delete_all", &rt_assoc_delete_all);
    expose("rt_assoc_default_ptr", &rt_assoc_default_ptr);
    expose("rt_assoc_reset", &rt_assoc_reset);
    expose("rt_assoc_num", &rt_assoc_num);
    expose("rt_assoc_first", &rt_assoc_first);
    expose("rt_assoc_last", &rt_assoc_last);
    expose("rt_assoc_next", &rt_assoc_next);
    expose("rt_assoc_prev", &rt_assoc_prev);
    expose("rt_assoc_assign", &rt_assoc_assign);
    expose("rt_assoc_move", &rt_assoc_move);
    expose("rt_intra_alloc", &rt_intra_alloc);
    expose("rt_intra_alloc_rooted", &rt_intra_alloc_rooted);
    expose("rt_intra_cb", &rt_intra_cb);
    expose("rt_intra_now", &rt_intra_now);
    expose("rt_intra_moment", &rt_intra_moment);
    expose("rt_intra_ready_base", &rt_intra_ready_base);
    expose("rt_intra_ready_count", &rt_intra_ready_count);
    expose("rt_intra_any", &rt_intra_any);
    expose("rt_intra_release", &rt_intra_release);
    expose("rt_intra_release_rooted", &rt_intra_release_rooted);
    expose("rt_intra_reset", &rt_intra_reset);
    expose("rt_intra_event_register", &rt_intra_event_register);
    expose("rt_intra_event_register_group", &rt_intra_event_register_group);
    expose("rt_intra_event_fire", &rt_intra_event_fire);
    expose("rt_inertial_buf", &rt_inertial_buf);
    expose("rt_inertial_decide", &rt_inertial_decide);
    expose("rt_inertial_cb", &rt_inertial_cb);
    expose("rt_dpi_pack_logicvec", &rt_dpi_pack_logicvec);
    expose("rt_dpi_unpack_logicvec", &rt_dpi_unpack_logicvec);
    expose("rt_dpi_str_out", &rt_dpi_str_out);
    // svdpi.h helper API (LRM Annex H): the packed-vector accessors DPI C calls.
    // A DPI object (--dpi-lib *.o) resolves these against the JITDylib.
    expose("svDpiVersion", &svDpiVersion);
    expose("svGetBitselBit", &svGetBitselBit);
    expose("svGetBitselLogic", &svGetBitselLogic);
    expose("svPutBitselBit", &svPutBitselBit);
    expose("svPutBitselLogic", &svPutBitselLogic);
    expose("svGetPartselBit", &svGetPartselBit);
    expose("svGetPartselLogic", &svGetPartselLogic);
    expose("svPutPartselBit", &svPutPartselBit);
    expose("svPutPartselLogic", &svPutPartselLogic);
    expose("svGetScope", &svGetScope);
    expose("svSetScope", &svSetScope);
    expose("svGetNameFromScope", &svGetNameFromScope);
    expose("svGetScopeFromName", &svGetScopeFromName);
    expose("svPutUserData", &svPutUserData);
    expose("svGetUserData", &svGetUserData);
    expose("rt_svdpi_scope_register", &rt_svdpi_scope_register);
    expose("rt_svdpi_scope_enter", &rt_svdpi_scope_enter);
    expose("rt_svdpi_scope_leave", &rt_svdpi_scope_leave);
    expose("rt_svdpi_scope_index", &rt_svdpi_scope_index);
    expose("rt_dpi_export_no_scope", &rt_dpi_export_no_scope);
    expose("svDimensions", &svDimensions);
    expose("svSize", &svSize);
    expose("svLeft", &svLeft);
    expose("svRight", &svRight);
    expose("svLow", &svLow);
    expose("svHigh", &svHigh);
    expose("svIncrement", &svIncrement);
    expose("svSizeOfArray", &svSizeOfArray);
    expose("svGetArrayPtr", &svGetArrayPtr);
    expose("svGetArrElemPtr1", &svGetArrElemPtr1);
    expose("svGetBitArrElem1VecVal", &svGetBitArrElem1VecVal);
    expose("svPutBitArrElem1VecVal", &svPutBitArrElem1VecVal);
    expose("svGetLogicArrElem1VecVal", &svGetLogicArrElem1VecVal);
    expose("svPutLogicArrElem1VecVal", &svPutLogicArrElem1VecVal);
    expose("rt_string_deinit", &rt_string_deinit);
    expose("rt_string_assign", &rt_string_assign);
    expose("rt_string_move", &rt_string_move);
    expose("rt_string_assign_bytes", &rt_string_assign_bytes);
    expose("rt_string_len", &rt_string_len);
    expose("rt_string_data", &rt_string_data);
    expose("rt_string_concat", &rt_string_concat);
    expose("rt_string_repl", &rt_string_repl);
    expose("rt_string_repl_invalid", &rt_string_repl_invalid);
    expose("rt_string_cmp", &rt_string_cmp);
    expose("rt_string_icmp", &rt_string_icmp);
    expose("rt_string_substr", &rt_string_substr);
    expose("rt_enum_name", &rt_enum_name);
    expose("rt_string_toupper", &rt_string_toupper);
    expose("rt_string_tolower", &rt_string_tolower);
    expose("rt_string_putc", &rt_string_putc);
    expose("rt_string_getc", &rt_string_getc);
    expose("rt_string_from_packed", &rt_string_from_packed);
    expose("rt_string_append_packed", &rt_string_append_packed);
    expose("rt_string_to_packed", &rt_string_to_packed);
    expose("rt_string_atoi", &rt_string_atoi);
    expose("rt_string_atohex", &rt_string_atohex);
    expose("rt_string_atooct", &rt_string_atooct);
    expose("rt_string_atobin", &rt_string_atobin);
    expose("rt_string_atoreal", &rt_string_atoreal);
    expose("rt_string_itoa", &rt_string_itoa);
    expose("rt_string_hextoa", &rt_string_hextoa);
    expose("rt_string_octtoa", &rt_string_octtoa);
    expose("rt_string_bintoa", &rt_string_bintoa);
    expose("rt_string_realtoa", &rt_string_realtoa);
    expose("rt_wheel_init", &rt_wheel_init);
    expose("rt_wheel_deinit", &rt_wheel_deinit);
    expose("rt_wheel_now", &rt_wheel_now);
    expose("rt_wheel_schedule", &rt_wheel_schedule);
    expose("rt_wheel_schedule_rel", &rt_wheel_schedule_rel);
    expose("rt_wheel_tick", &rt_wheel_tick);
    expose("rt_wheel_advance", &rt_wheel_advance);
#ifdef CLOTHO_EXTRA_ASSERTS
    // The scheduler trace's events (docs/design/scheduler-trace.md): exposed only where the
    // checker is, so a shipped build has no rt_trace_* symbol for generated code to name.
    expose("rt_trace_spawn", &rt_trace_spawn);
    expose("rt_trace_subscribe", &rt_trace_subscribe);
    expose("rt_trace_subscribe_event", &rt_trace_subscribe_event);
    expose("rt_trace_waits_for", &rt_trace_waits_for);
    expose("rt_trace_change", &rt_trace_change);
    expose("rt_trace_park", &rt_trace_park);
    expose("rt_trace_wake", &rt_trace_wake);
    expose("rt_trace_dispatch", &rt_trace_dispatch);
    expose("rt_trace_resume", &rt_trace_resume);
    expose("rt_trace_end", &rt_trace_end);
    expose("rt_trace_region", &rt_trace_region);
    expose("rt_trace_nba_create", &rt_trace_nba_create);
    expose("rt_trace_nba_stage", &rt_trace_nba_stage);
    expose("rt_trace_nba_event", &rt_trace_nba_event);
    expose("rt_trace_nba_pass", &rt_trace_nba_pass);
    expose("rt_trace_pend", &rt_trace_pend);
    expose("rt_trace_trigger", &rt_trace_trigger);
    expose("rt_trace_block", &rt_trace_block);
    expose("rt_trace_disable", &rt_trace_disable);
    expose("rt_trace_abort", &rt_trace_abort);
    expose("rt_trace_fork", &rt_trace_fork);
    expose("rt_trace_child_done", &rt_trace_child_done);
    expose("rt_trace_join", &rt_trace_join);
    expose("rt_trace_inertial_arm", &rt_trace_inertial_arm);
    expose("rt_trace_override_state", &rt_trace_override_state);
    expose("rt_trace_override_apply", &rt_trace_override_apply);
    expose("rt_trace_override_resolve", &rt_trace_override_resolve);
    expose("rt_trace_once", &rt_trace_once);
#endif
    // libc mem* helpers that LLVM's loop-idiom pass synthesizes under -O (a
    // zeroing loop becomes memset, a copy loop memcpy, etc.). A dynamically
    // linked clotho resolves these through the process symbol table below, but
    // glibc's mem* are IFUNCs that dlsym cannot resolve in a fully static
    // binary, so bind them to the host implementations directly.
    expose("memset", &std::memset);
    expose("memcpy", &std::memcpy);
    expose("memmove", &std::memmove);
    expose("memcmp", &std::memcmp);
    expose("clotho_census_write", &clotho_census_write);
    expose("clotho_census_addr", &clotho_census_addr);
    expose("clotho_spec_fire", &clotho_spec_fire);
    expose("clotho_spec_fire2", &clotho_spec_fire2);
    expose("clotho_spec_watch", &clotho_spec_watch);
    expose("clotho_spec_broken", &clotho_spec_broken);
#if defined(__MINGW32__)
    // Symbols a MinGW target emits that live in the static CRT and libgcc, where
    // the process-symbol generator below cannot see them: the 128-bit division
    // helpers, and ___chkstk_ms, the stack-probe helper for frames larger than a
    // page, which process bodies with wide state reach readily (x86_64 only;
    // AArch64 Windows has no such symbol).
    expose("__divti3", &__divti3);
    expose("__modti3", &__modti3);
    expose("__udivti3", &__udivti3);
    expose("__umodti3", &__umodti3);
#if defined(__x86_64__)
    expose("___chkstk_ms", &___chkstk_ms);
#endif
#endif
    if (auto err = jd.define(llvm::orc::absoluteSymbols(std::move(rt_syms)))) {
        llvm::errs() << "jit: " << llvm::toString(std::move(err)) << "\n";
        return -1;
    }

    // Load each --dpi-lib for DPI-C (LRM 35), dispatched by file format — the two
    // ORC loaders differ in linking model, not in import-vs-export:
    //   * .o / .a (relocatable object): LLJIT::addObjectFile links it INTO the
    //     JITDylib, so its undefined symbols resolve against the design — the C's
    //     `import` calls bind to the design AND its `export` calls bind to the
    //     JIT-compiled export thunks. Two-way; required for export.
    //   * .so (sealed shared object): dlopen'd via DynamicLibrarySearchGenerator;
    //     ORC can only read symbols out of it (import), never inject a JIT'd thunk
    //     into it. One-way, import only.
    for (const std::string& lib : config.dpi_libs) {
        const bool is_object = lib.ends_with(".o") || lib.ends_with(".a");
        if (is_object) {
            auto buf = llvm::MemoryBuffer::getFile(lib);
            if (!buf) {
                llvm::errs() << "jit: cannot read DPI object '" << lib
                             << "': " << buf.getError().message() << "\n";
                return -1;
            }
            if (auto err = (*jit)->addObjectFile(jd, std::move(*buf))) {
                llvm::errs() << "jit: cannot link DPI object '" << lib
                             << "': " << llvm::toString(std::move(err)) << "\n";
                return -1;
            }
        } else {
            // A .so cannot satisfy an export round trip: Load dlopen's it, which
            // binds its undefined symbols against the process at load time, so the
            // C's `foo` can never reach the JIT-emitted thunk living in ORC-managed
            // memory. Fail loudly rather than leave the C calling into nothing.
            if (!m.dpi_exports.empty()) {
                llvm::errs() << "jit: DPI library '" << lib
                             << "' is a shared object, but this design has export \"DPI-C\" "
                                "functions; export needs a relocatable object (--dpi-lib "
                                "<file>.o or .a) that can be linked into the JIT\n";
                return -1;
            }
            auto gen = llvm::orc::DynamicLibrarySearchGenerator::Load(
              lib.c_str(), (*jit)->getDataLayout().getGlobalPrefix());
            if (!gen) {
                llvm::errs() << "jit: cannot load DPI library '" << lib
                             << "': " << llvm::toString(gen.takeError()) << "\n";
                return -1;
            }
            jd.addGenerator(std::move(*gen));
        }
    }

    // The DPI .so generators above are searched before the process symbol table
    // below, so a --dpi-lib definition wins over a same-named libc or libgcc symbol
    // (a process generator added first answers `getpid` itself and the library's
    // never runs). A .o / .a is linked into the JITDylib and wins outright. The
    // runtime's own rt_* names are absolute symbols, defined before any generator.
#if defined(_WIN32)
    // Resolve C library names against the C runtime clotho itself links. The
    // process-wide search below walks every loaded module, and msvcrt.dll, which
    // system DLLs load, exports the same names with its own stdio buffers and
    // heap: a DPI import of `puts` bound there printed out of order with
    // $display, and memory allocated by one runtime and freed by the other would
    // corrupt a heap. Which runtime that is is fixed at compile time; mingw-w64
    // defines _UCRT when it targets the Universal CRT.
#if defined(_UCRT)
    constexpr const char* crt_module = "ucrtbase.dll";
#else
    constexpr const char* crt_module = "msvcrt.dll";
#endif
    auto crt_gen = llvm::orc::DynamicLibrarySearchGenerator::Load(crt_module, (*jit)->getDataLayout().getGlobalPrefix());
    if (!crt_gen) {
        llvm::errs() << "jit: " << llvm::toString(crt_gen.takeError()) << "\n";
        return -1;
    }
    jd.addGenerator(std::move(*crt_gen));
#endif

    // Resolve the compiler-rt/libgcc builtins the backend emits for wide
    // (>64-bit) arithmetic: __multi3 for multiply, __udivti3 / __umodti3 and
    // their signed siblings for divide/modulo. They are linked into this process
    // (libgcc_s), so expose the process symbol table to the JIT for the libcalls.
    auto builtins = llvm::orc::DynamicLibrarySearchGenerator::GetForCurrentProcess(
      (*jit)->getDataLayout().getGlobalPrefix());
    if (!builtins) {
        llvm::errs() << "jit: " << llvm::toString(builtins.takeError()) << "\n";
        return -1;
    }
    jd.addGenerator(std::move(*builtins));

    // Every module is optimized on the pool and handed to ORC, which compiles them
    // when `clotho_main` is looked up below. A tier-up keeps their unoptimized
    // bitcode to recompile from.
    std::vector<ModuleBitcode> kept;
    if (auto err = for_each_optimized_module(
          built,
          std::move(ctx),
          config,
          [&](size_t, OwnedModule&& unit) {
              llvm::orc::ThreadSafeContext tsc(std::move(unit.ctx));
              return (*jit)->addIRModule(llvm::orc::ThreadSafeModule(std::move(unit.module), std::move(tsc)));
          },
          config.tier_up_after.has_value() ? &kept : nullptr)) {
        llvm::errs() << "jit: " << llvm::toString(std::move(err)) << "\n";
        return -1;
    }

    // Looking up `clotho_main` materializes the root module through the compile
    // layer; its references to the unit modules' group functions materialize
    // those in turn, i.e. eagerly compiles the whole design.
    const auto t_lookup = std::chrono::steady_clock::now();
    auto       sym      = (*jit)->lookup("clotho_main");
    if (!sym) {
        llvm::errs() << "jit: " << llvm::toString(sym.takeError()) << "\n";
        return -1;
    }
    if (stat) {
        fprintf(stderr, "PARALLEL_STAT lookup(clotho_main) [ORC codegen]: %.1f ms\n", ms_since(t_lookup));
    }
    std::unique_ptr<TierUp> tier;
    if (config.tier_up_after.has_value()) {
        tier = TierUp::create(**jit,
                              std::move(swap_target),
                              std::move(kept),
                              std::move(built.swap_entries),
                              built.feedback,
                              config,
                              std::move(built.spec),
                              built.stability);
        if (tier == nullptr) {
            return -1;
        }
    }
    const bool census_on = !config.census_report.empty();
    if (census_on) {
        std::vector<uint64_t*> arrays;
        std::vector<uint32_t>  sizes;
        for (const census::Owner& owner : built.census.owners) {
            auto addr = (*jit)->lookup(owner.symbol);
            if (!addr) {
                llvm::errs() << "jit: census counters '" << owner.symbol << "': " << llvm::toString(addr.takeError())
                             << "\n";
                return -1;
            }
            arrays.push_back(addr->toPtr<uint64_t*>());
            sizes.push_back(std::max<uint32_t>(owner.counters, 1));
        }
        census::arm(config.census_t1, config.census_t2, std::move(arrays), std::move(sizes));
    }
    std::unique_ptr<stability::Sampler> sampler;
    if (!config.stability_report.empty()) {
        sampler = make_sampler(**jit, built.stability, config);
        if (sampler == nullptr) {
            return -1;
        }
    }
    if (tier != nullptr) {
        tier->set_sampler(sampler.get());
    }
    StepHooks hooks{ .tier = tier.get(), .sampler = sampler.get(), .census = census_on };

    auto* fn = sym->toPtr<int32_t (*)()>();
    if (timings != nullptr) {
        timings->llvm_ms += ms_since(t_llvm);
    }

    std::vector<const char*> pa_ptrs;
    std::vector<uint32_t>    pa_lens;
    pa_ptrs.reserve(plusargs.size());
    pa_lens.reserve(plusargs.size());
    for (const std::string_view pa : plusargs) {
        pa_ptrs.push_back(pa.data());
        pa_lens.push_back(static_cast<uint32_t>(pa.size()));
    }
    const rt_run_config run_config = {
        .plusargs        = pa_ptrs.data(),
        .plusarg_lens    = pa_lens.data(),
        .plusarg_count   = static_cast<uint32_t>(pa_ptrs.size()),
        .system_access   = static_cast<int32_t>(config.allow_system),
        .loose_stale_ref = config.loose_stale_ref ? 1 : 0,
        .has_stop_time   = config.stop_time_fs.has_value() ? 1 : 0,
        .stop_fs         = config.stop_time_fs.value_or(0),
        .tick_fs         = m.tick_fs,
        .step_hook       = tier != nullptr || sampler != nullptr || census_on ? &StepHooks::step : nullptr,
        .step_hook_arg   = &hooks,
    };

    // Simulation phase: run the compiled design. A $finish does not unwind
    // anything here -- it returns through the design's own frames and the drain
    // loop stops -- so this is an ordinary call.
    // Experiment: `perf stat -D -1 --control fifo:<CLOTHO_PERF_CTL_SIM>` counts the
    // simulation phase only.
    const auto perf_ctl = [](const char* what) {
        if (const char* const ctl = std::getenv("CLOTHO_PERF_CTL_SIM"); ctl != nullptr) {
            if (std::FILE* const f = std::fopen(ctl, "w")) {
                std::fputs(what, f);
                std::fclose(f);
            }
        }
    };
    perf_ctl("enable\n");
    const auto    t_sim = std::chrono::steady_clock::now();
    const int32_t rc    = rt_run(&run_config, fn);
    perf_ctl("disable\n");
    if (timings != nullptr) {
        timings->sim_ms += ms_since(t_sim);
    }
    if (!config.feedback_report.empty() || !config.feedback_save.empty()) {
        write_feedback(**jit, built.feedback, config);
    }
    if (census_on) {
        write_text(census::report(built.census,
                                  [&](const std::string& name) -> const void* {
                                      auto addr = (*jit)->lookup(name);
                                      if (!addr) {
                                          llvm::consumeError(addr.takeError());
                                          return nullptr;
                                      }
                                      return addr->toPtr<const void*>();
                                  }),
                   config.census_report,
                   "census");
    }
    if (sampler != nullptr) {
        write_text(sampler->report(), config.stability_report, "--stability");
    }
#ifdef CLOTHO_EXTRA_ASSERTS
    // The run is over and nothing of the design is on this stack, so the hook may throw.
    if (const char* const rule = rt_trace_rule(); rule != nullptr && g_trace_hook) {
        g_trace_hook(TraceViolation{ rule, rt_trace_report() });
    }
#endif
    return rc;
}

} // namespace clotho::ir
