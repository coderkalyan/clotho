#include "Jit.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <llvm/ADT/ScopeExit.h>
#include <llvm/ExecutionEngine/JITEventListener.h>
#include <llvm/ExecutionEngine/Orc/AbsoluteSymbols.h>
#include <llvm/ExecutionEngine/Orc/Core.h>
#include <llvm/ExecutionEngine/Orc/ExecutionUtils.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/ExecutionEngine/Orc/MapperJITLinkMemoryManager.h>
#include <llvm/ExecutionEngine/Orc/MemoryMapper.h>
#include <llvm/ExecutionEngine/Orc/ObjectLinkingLayer.h>
#include <llvm/ExecutionEngine/Orc/ObjectTransformLayer.h>
#include <llvm/ExecutionEngine/Orc/RTDyldObjectLinkingLayer.h>
#include <llvm/ExecutionEngine/Orc/SelfExecutorProcessControl.h>
#include <llvm/ExecutionEngine/Orc/Shared/ExecutorAddress.h>
#include <llvm/ExecutionEngine/Orc/TaskDispatch.h>
#include <llvm/ExecutionEngine/SectionMemoryManager.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SmallVectorMemoryBuffer.h>
#include <llvm/Support/Threading.h>
#include <llvm/Support/raw_ostream.h>

#include "Codegen.h"
#include "CoffArm64.h"
#include "TierUp.h"
#include "ir/llvm/RuntimeBitcode.h"
#include "runtime/Runtime.h"
#include "runtime/Trace.h"
#include "runtime/svdpi.h"

// The 128-bit arithmetic helpers the backend emits for wide (>64-bit) operands.
// The process symbol table has them only where the C++ runtime's support library
// is a shared one (libgcc_s). A release links it statically (CLOTHO_STATIC_RUNTIME),
// as MinGW always does, and a statically linked helper is hidden, so the JIT has to
// be given its address. Naming it here also makes the linker include it.
extern "C" {
__int128          __divti3(__int128, __int128);
__int128          __modti3(__int128, __int128);
unsigned __int128 __udivti3(unsigned __int128, unsigned __int128);
unsigned __int128 __umodti3(unsigned __int128, unsigned __int128);
float             __floattisf(__int128);
double            __floattidf(__int128);
float             __floatuntisf(unsigned __int128);
double            __floatuntidf(unsigned __int128);
}
#if defined(__MINGW32__) && defined(__x86_64__)
// libgcc's stack-probe helper, x86_64-only — AArch64 Windows has no such
// symbol. Declared here only to take its address; the calling convention is
// private to the compiler, so it is never called from C++.
extern "C" void ___chkstk_ms(void);
#endif

namespace clotho::ir {

namespace {

// The ORC layer for the linker that `link` says the objects are compiled for. `perf` adds
// the listener that writes a jitdump, which only RuntimeDyld has.
llvm::Expected<std::unique_ptr<llvm::orc::ObjectLayer>> linking_layer(CodegenSpec::Link                    link,
                                                                      bool                                 perf,
                                                                      llvm::orc::ExecutionSession&         es,
                                                                      llvm::jitlink::JITLinkMemoryManager& memory) {
    switch (link) {
        case CodegenSpec::Link::JitLink:
            assert(!perf && "a jitdump needs RuntimeDyld");
            return std::make_unique<llvm::orc::ObjectLinkingLayer>(es, memory);
        case CodegenSpec::Link::RuntimeDyld: {
            auto layer = std::make_unique<llvm::orc::RTDyldObjectLinkingLayer>(
              es, [](const llvm::MemoryBuffer&) { return std::make_unique<llvm::SectionMemoryManager>(); });
            if (es.getTargetTriple().isOSBinFormatCOFF()) {
                // As LLJIT sets them up: COFF objects have symbols that their IR did not.
                layer->setOverrideObjectFlagsWithResponsibilityFlags(true);
                layer->setAutoClaimResponsibilityForObjectSymbols(true);
            }
            if (!perf) {
                return layer;
            }
            // Null unless LLVM was built with -DLLVM_USE_PERF=ON.
            if (auto* const listener = llvm::JITEventListener::createPerfJITEventListener()) {
                // Leaked deliberately: the listener must outlive the layer, and
                // both live until process exit. LLVM offers no owning handle.
                layer->registerJITEventListener(*listener);
            } else {
                llvm::errs() << "jit: perf jitdump requested but this LLVM lacks "
                                "perf support (LLVM_USE_PERF); no symbols emitted\n";
            }
            return layer;
        }
        case CodegenSpec::Link::Executable:
            break;
    }
    llvm_unreachable("a JIT does not link an executable");
}

// Links the objects of a design without telling ORC which of them refer to which. ORC would keep
// each one waiting for all it depends on, directly or not, and update the ones that wait whenever
// one is linked, which takes time quadratic in the number of objects if they refer to each other.
// The design runs only when all of them are linked, which wait() ensures instead.
class LinkTogether : public llvm::orc::ObjectLinkingLayer::Plugin {
public:
    // Concerns the objects of `jd` only. A tier-up adds others later, and looks each one up.
    explicit LinkTogether(const llvm::orc::JITDylib& jd)
      : jd_(jd) {}

    void modifyPassConfig(llvm::orc::MaterializationResponsibility& mr,
                          llvm::jitlink::LinkGraph&,
                          llvm::jitlink::PassConfiguration& config) override {
        if (&mr.getTargetJITDylib() != &jd_) {
            return;
        }
        {
            const std::lock_guard<std::mutex> lock(mu_);
            ++linking_;
        }
        // The addresses of external symbols are known by now, and ORC ignores absolute ones.
        config.PreFixupPasses.push_back([](llvm::jitlink::LinkGraph& g) {
            std::vector<llvm::jitlink::Symbol*> resolved;
            for (llvm::jitlink::Symbol* const s : g.external_symbols()) {
                if (s->getAddress()) {
                    resolved.push_back(s);
                }
            }
            for (llvm::jitlink::Symbol* const s : resolved) {
                g.makeAbsolute(*s, s->getAddress());
            }
            return llvm::Error::success();
        });
    }

    llvm::Error notifyEmitted(llvm::orc::MaterializationResponsibility& mr) override {
        done(mr, true);
        return llvm::Error::success();
    }

    llvm::Error notifyFailed(llvm::orc::MaterializationResponsibility& mr) override {
        done(mr, false);
        return llvm::Error::success();
    }

    llvm::Error notifyRemovingResources(llvm::orc::JITDylib&, llvm::orc::ResourceKey) override {
        return llvm::Error::success();
    }

    void notifyTransferringResources(llvm::orc::JITDylib&, llvm::orc::ResourceKey, llvm::orc::ResourceKey) override {}

    // Returns when every object that a symbol already looked up needs is linked, directly or
    // through another: an object counts from before it has addresses, and one that refers to it is
    // not linked until it has. False if one failed, which ORC has reported.
    bool wait() {
        std::unique_lock<std::mutex> lock(mu_);
        cv_.wait(lock, [&] { return linking_ == 0; });
        return !failed_;
    }

private:
    void done(const llvm::orc::MaterializationResponsibility& mr, bool ok) {
        if (&mr.getTargetJITDylib() != &jd_) {
            return;
        }
        const std::lock_guard<std::mutex> lock(mu_);
        assert(linking_ != 0 && "an object that is done was being linked");
        --linking_;
        failed_ |= !ok;
        cv_.notify_all();
    }

    const llvm::orc::JITDylib& jd_;
    std::mutex                 mu_;
    std::condition_variable    cv_;
    size_t                     linking_ = 0;
    bool                       failed_  = false;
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

    static void step(void* self) {
        const StepHooks& h = *static_cast<const StepHooks*>(self);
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

int run_jit(Module&                           m,
            Timings*                          timings,
            const SimulationConfig&           config,
            std::span<const std::string_view> plusargs,
            const LocResolver&                resolve) {
    // LLVM compile phase: build the module (IR gen + coroutine/opt passes), then
    // below, JIT codegen triggered by looking up clotho_main.
    const auto t_llvm = std::chrono::steady_clock::now();

    auto host = host_target();
    if (!host) {
        llvm::errs() << "jit: " << llvm::toString(host.takeError()) << "\n";
        return -1;
    }
    const bool        jitlink = !config.perf_jitdump && !host->getTargetTriple().isOSBinFormatCOFF();
    const CodegenSpec spec =
      codegen_spec(*host, jitlink ? CodegenSpec::Link::JitLink : CodegenSpec::Link::RuntimeDyld, config);
    // build_modules_unoptimized lays every struct out for the machine that code is generated for.
    auto tm = target_machine(spec);
    if (!tm) {
        llvm::errs() << "jit: " << llvm::toString(tm.takeError()) << "\n";
        return -1;
    }

    // The design's modules are built into one context; compile_modules moves each into a
    // context of its own to compile them concurrently.
    auto ctx = std::make_unique<llvm::LLVMContext>();
    // The JIT needs runnable code, so the coroutines are lowered whatever the caller's config
    // says (lower_coro = false is for looking at the IR).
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

    llvm::orc::LLJITBuilder builder;
    // For the support module LLJIT compiles for itself.
    builder.setJITTargetMachineBuilder(jit_machine_builder(spec));

    // Every unit's code and data in one reservation. Generated code reaches the
    // globals of other units PC-relatively (DesignEmitter::sym marks them dso_local),
    // which needs all of them within 2 GiB of each other. The default memory
    // manager maps each unit separately, and under ASan's allocator those mappings
    // landed far apart and failed to link ("out of range of Delta32 fixup"). The
    // reservation is address space only. A design whose code and data outgrow it
    // gets a second reservation, which may land out of range and fail that way.
    // RTDyld targets (COFF) do not use this memory manager.
    constexpr size_t kJitReservationBytes = size_t{ 1 } << 30;
    builder.setMemoryManagerCreator([](llvm::orc::ExecutionSession&)
                                      -> llvm::Expected<std::unique_ptr<llvm::jitlink::JITLinkMemoryManager>> {
        return llvm::orc::MapperJITLinkMemoryManager::CreateWithMapper<llvm::orc::InProcessMemoryMapper>(
          kJitReservationBytes);
    });
    // The objects link concurrently.
    auto epc = llvm::orc::SelfExecutorProcessControl::Create(
      nullptr, std::make_unique<llvm::orc::DynamicThreadPoolTaskDispatcher>(n_jobs));
    if (!epc) {
        llvm::errs() << "jit: " << llvm::toString(epc.takeError()) << "\n";
        return -1;
    }
    builder.setExecutorProcessControl(std::move(*epc));
    builder.setObjectLinkingLayerCreator(
      [&](llvm::orc::ExecutionSession& es, llvm::jitlink::JITLinkMemoryManager& memory) {
          return linking_layer(spec.link, config.perf_jitdump, es, memory);
      });

    auto jit = builder.create();
    if (!jit) {
        llvm::errs() << "jit: " << llvm::toString(jit.takeError()) << "\n";
        return -1;
    }
    // Wait for the compile threads before the JIT goes. RTDyldObjectLinkingLayer (COFF,
    // and --perf-jitdump) wakes a lookup before the compiling thread has filed the
    // object's memory under its resource tracker, and ending the session removes the
    // trackers before it waits: a short run then reports "Resource tracker became
    // defunct". Declared before everything that looks symbols up, so it runs after.
    const llvm::scope_exit wait_for_compiles(
      [&] { (*jit)->getExecutionSession().getExecutorProcessControl().getDispatcher().shutdown(); });

    std::shared_ptr<LinkTogether> together;
    if (jitlink) {
        together = std::make_shared<LinkTogether>((*jit)->getMainJITDylib());
        static_cast<llvm::orc::ObjectLinkingLayer&>((*jit)->getObjLinkingLayer()).addPlugin(together);
    }

    // Every object the JIT links, the design's and a --dpi-lib one alike, passes
    // through the transform layer. On Windows on Arm, LLVM 23's RuntimeDyld mislinks a
    // load at a nonzero offset from a symbol (see fix_coff_arm64_ldr_addends): every
    // design with an always_comb crashed on its seed table's late-handle load.
    if ((*jit)->getTargetTriple().isAArch64() && (*jit)->getTargetTriple().isOSBinFormatCOFF()) {
        (*jit)->getObjTransformLayer().setTransform(fix_coff_arm64_ldr_addends);
    }

    // Expose the parts of the native runtime the design uses as absolute symbols, mapped
    // directly to the host addresses. The runtime is plain native code statically linked
    // into this process.
    auto&                jd = (*jit)->getMainJITDylib();
    llvm::orc::SymbolMap rt_syms;
    auto                 expose = [&](llvm::StringRef name, auto* fn) {
        rt_syms[(*jit)->mangleAndIntern(name)] = {
            llvm::orc::ExecutorAddr::fromPtr(fn),
            llvm::JITSymbolFlags::Exported | llvm::JITSymbolFlags::Callable,
        };
    };
    const auto expose_runtime = [&](const RuntimeSymbol& s) {
        llvm::JITSymbolFlags flags = llvm::JITSymbolFlags::Exported;
        if (s.is_function) {
            flags |= llvm::JITSymbolFlags::Callable;
        }
        rt_syms[(*jit)->mangleAndIntern(s.name)] = { llvm::orc::ExecutorAddr::fromPtr(s.address), flags };
    };
    std::ranges::for_each(built.runtime_symbols, expose_runtime);
    std::ranges::for_each(runtime_bitcode_callees(), expose_runtime);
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
    // libc mem* helpers that LLVM's loop-idiom pass synthesizes under -O (a
    // zeroing loop becomes memset, a copy loop memcpy, etc.). A dynamically
    // linked clotho resolves these through the process symbol table below, but
    // glibc's mem* are IFUNCs that dlsym cannot resolve in a fully static
    // binary, so bind them to the host implementations directly.
    expose("memset", &std::memset);
    expose("memcpy", &std::memcpy);
    expose("memmove", &std::memmove);
    expose("memcmp", &std::memcmp);
    // The 128-bit arithmetic helpers (declared above), which the process-symbol
    // generator below cannot see when they are linked statically.
    expose("__divti3", &__divti3);
    expose("__modti3", &__modti3);
    expose("__udivti3", &__udivti3);
    expose("__umodti3", &__umodti3);
    expose("__floattisf", &__floattisf);
    expose("__floattidf", &__floattidf);
    expose("__floatuntisf", &__floatuntisf);
    expose("__floatuntidf", &__floatuntidf);
#if defined(__MINGW32__) && defined(__x86_64__)
    // ___chkstk_ms, the stack-probe helper for frames larger than a page, which
    // process bodies with wide state reach readily; it lives in the static CRT.
    expose("___chkstk_ms", &___chkstk_ms);
#endif
    if (auto err = jd.define(llvm::orc::absoluteSymbols(std::move(rt_syms)))) {
        llvm::errs() << "jit: " << llvm::toString(std::move(err)) << "\n";
        return -1;
    }

    // Load each --dpi-lib for DPI-C (LRM 35), dispatched by file format — the two
    // ORC loaders differ in linking model, not in import-vs-export:
    //   * .o (relocatable object): LLJIT::addObjectFile links it INTO the
    //     JITDylib, so its undefined symbols resolve against the design — the C's
    //     `import` calls bind to the design AND its `export` calls bind to the
    //     JIT-compiled export thunks. Two-way; required for export.
    //   * .a (archive of relocatable objects): a StaticLibraryDefinitionGenerator
    //     links, into the same JITDylib and so the same two ways, each member that
    //     defines a symbol the design or an earlier object needs, as `ld` does.
    //   * .so (sealed shared object): dlopen'd via DynamicLibrarySearchGenerator;
    //     ORC can only read symbols out of it (import), never inject a JIT'd thunk
    //     into it. One-way, import only.
    for (const std::string& lib : config.dpi_libs) {
        const bool is_object = lib.ends_with(".o");
        if (lib.ends_with(".a")) {
            auto gen = llvm::orc::StaticLibraryDefinitionGenerator::Load((*jit)->getObjLinkingLayer(), lib.c_str());
            if (!gen) {
                llvm::errs() << "jit: cannot link DPI archive '" << lib
                             << "': " << llvm::toString(gen.takeError()) << "\n";
                return -1;
            }
            jd.addGenerator(std::move(*gen));
            continue;
        }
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

    // The DPI .so and .a generators above are searched before the process symbol
    // table below, so a --dpi-lib definition wins over a same-named libc or libgcc
    // symbol (a process generator added first answers `getpid` itself and the
    // library's never runs). A .o is linked into the JITDylib and wins outright. The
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

    // Everything else the generated code calls outside the runtime is in the C
    // library (libm's routines, BodyEmitter::libm_call), which every build links
    // shared, so expose the process symbol table to the JIT for those calls. The runtime's
    // own names are left out: a host that exports its symbols, as clotho_test does, would
    // otherwise supply one the design was not given above, which `clotho` cannot.
    const char prefix  = (*jit)->getDataLayout().getGlobalPrefix();
    auto       process = llvm::orc::DynamicLibrarySearchGenerator::GetForCurrentProcess(
      prefix, [prefix](const llvm::orc::SymbolStringPtr& symbol) {
          llvm::StringRef name = *symbol;
          if (prefix != '\0') {
              name.consume_front(llvm::StringRef(&prefix, 1));
          }
          return !name.starts_with("rt_");
      });
    if (!process) {
        llvm::errs() << "jit: " << llvm::toString(process.takeError()) << "\n";
        return -1;
    }
    jd.addGenerator(std::move(*process));

    // A tier-up keeps the modules' unoptimized bitcode to recompile from.
    std::vector<ModuleBitcode> kept;
    const auto                 link = [&](size_t, const std::string& name, llvm::SmallVector<char, 0>&& object) {
        return (*jit)->addObjectFile(std::make_unique<llvm::SmallVectorMemoryBuffer>(
          std::move(object), name + "-jitted-objectbuffer", /*RequiresNullTerminator=*/false));
    };
    if (auto err = compile_modules(
          built, std::move(ctx), config, spec, link, config.tier_up_after.has_value() ? &kept : nullptr)) {
        llvm::errs() << "jit: " << llvm::toString(std::move(err)) << "\n";
        return -1;
    }

    // Looking up `clotho_main` links the root object, and with it every object that root
    // refers to, directly or through another.
    const auto t_lookup = std::chrono::steady_clock::now();
    auto       sym      = (*jit)->lookup("clotho_main");
    if (!sym) {
        llvm::errs() << "jit: " << llvm::toString(sym.takeError()) << "\n";
        return -1;
    }
    if (together != nullptr && !together->wait()) {
        return -1;
    }
    if (stat) {
        fprintf(stderr, "PARALLEL_STAT lookup(clotho_main) [link]: %.1f ms\n", ms_since(t_lookup));
    }
    std::unique_ptr<TierUp> tier;
    if (config.tier_up_after.has_value()) {
        tier = TierUp::create(**jit, spec, std::move(kept), std::move(built.swap_entries), built.feedback, config);
        if (tier == nullptr) {
            return -1;
        }
    }
    std::unique_ptr<stability::Sampler> sampler;
    if (!config.stability_report.empty()) {
        sampler = make_sampler(**jit, built.stability, config);
        if (sampler == nullptr) {
            return -1;
        }
    }
    StepHooks hooks{ .tier = tier.get(), .sampler = sampler.get() };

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
        .step_hook       = tier != nullptr || sampler != nullptr ? &StepHooks::step : nullptr,
        .step_hook_arg   = &hooks,
    };

    // Simulation phase: run the compiled design. A $finish does not unwind
    // anything here -- it returns through the design's own frames and the drain
    // loop stops -- so this is an ordinary call.
    const auto    t_sim = std::chrono::steady_clock::now();
    const int32_t rc    = rt_run(&run_config, fn);
    if (timings != nullptr) {
        timings->sim_ms += ms_since(t_sim);
    }
    if (!config.feedback_report.empty() || !config.feedback_save.empty()) {
        write_feedback(**jit, built.feedback, config);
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
