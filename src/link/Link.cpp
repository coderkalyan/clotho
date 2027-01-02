#include "link/Link.h"
#include "runtime/CApi.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include <lld/Common/Driver.h>
#include <llvm/ADT/SmallString.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/Object/Archive.h>
#include <llvm/Object/COFF.h>
#include <llvm/Object/COFFImportFile.h>
#include <llvm/Object/MachOUniversal.h>
#include <llvm/Object/ObjectFile.h>
#include <llvm/Object/SymbolicFile.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/raw_ostream.h>

#if defined(__linux__)
#include <elf.h>
#include <link.h>
LLD_HAS_DRIVER(elf)
#elif defined(__APPLE__)
#include <dlfcn.h>

#include <algorithm>
LLD_HAS_DRIVER(macho)
#elif defined(_WIN32)
LLD_HAS_DRIVER(coff)
LLD_HAS_DRIVER(mingw)
#endif

namespace clotho::link {

namespace {

std::string kit_path(const std::string& scratch, std::string_view name) {
    llvm::SmallString<256> path(scratch);
    llvm::sys::path::append(path, name);
    return std::string(path);
}

// Write every embedded file into `scratch`. False, with the reason on stderr,
// if one cannot be written.
bool extract_kit(const std::string& scratch) {
    for (size_t i = 0; i < kKitFileCount; ++i) {
        const KitFile&       file = kKitFiles[i];
        const std::string    path = kit_path(scratch, file.name);
        std::error_code      ec;
        llvm::raw_fd_ostream os(path, ec, llvm::sys::fs::OF_None);
        if (ec) {
            llvm::errs() << "clotho: cannot write '" << path << "': " << ec.message() << "\n";
            return false;
        }
        os.write(reinterpret_cast<const char*>(file.data), file.size);
    }
    return true;
}

bool is_shared_library(std::string_view lib) {
    return lib.ends_with(".so") || lib.find(".so.") != std::string_view::npos || lib.ends_with(".dylib");
}

#if !defined(__APPLE__)
// A shared library that a DPI library is, is linked against or loads may call any of the
// runtime's C API (src/runtime/CApi.def): export it all. lld by itself exports only what a
// library on its command line refers to. The functions are in every executable, since the
// runtime's reports call into the file that defines them (Svdpi.cpp), so the export is all
// that is asked for: `-u` would also take a member of a DPI archive that defines one of
// the names and that nothing calls. A Mach-O executable exports its globals as it is.
void export_c_api(std::vector<std::string>& args, std::span<const std::string> dpi_libs) {
    if (dpi_libs.empty()) {
        return;
    }
#if defined(_WIN32)
    constexpr const char* option = "--Xlink=-export:";
#else
    constexpr const char* option = "--export-dynamic-symbol=";
#endif
    for (const std::string_view name : kCApiProvided) {
        args.push_back(option + std::string(name));
    }
}
#endif

// The directory a shared DPI library is in, as an absolute path: where the
// executable looks for it when it runs.
std::string library_dir(const std::string& lib) {
    llvm::SmallString<256> path(lib);
    llvm::sys::fs::make_absolute(path);
    return std::string(llvm::sys::path::parent_path(path));
}

bool run_lld(const std::vector<std::string>& args, const lld::DriverDef& driver) {
    std::vector<const char*> argv;
    argv.reserve(args.size());
    for (const std::string& arg : args) {
        argv.push_back(arg.c_str());
    }
    const lld::Result result = lld::lldMain(argv, llvm::outs(), llvm::errs(), { driver });
    return result.retCode == 0;
}

// Add the global symbols that `binary` defines and leaves undefined: an object file or LLVM
// bitcode, or an archive or universal file of them. A shared library or a DLL's import
// record adds none: it is not linked in. False if part of it cannot be read.
bool collect_symbols(const llvm::object::Binary& binary,
                     llvm::LLVMContext&          context,
                     std::set<std::string>&      defined,
                     std::set<std::string>&      undefined) {
    bool       complete = true;
    const auto read     = [&](auto part) {
        if (!part) {
            llvm::consumeError(part.takeError());
            complete = false;
        } else if (!collect_symbols(**part, context, defined, undefined)) {
            complete = false;
        }
    };
    if (const auto* archive = llvm::dyn_cast<llvm::object::Archive>(&binary)) {
        llvm::Error err = llvm::Error::success();
        for (const auto& child : archive->children(err)) {
            read(child.getAsBinary(&context));
        }
        if (err) {
            llvm::consumeError(std::move(err));
            complete = false;
        }
    } else if (const auto* universal = llvm::dyn_cast<llvm::object::MachOUniversalBinary>(&binary)) {
        for (const auto& slice : universal->objects()) {
            // A slice is a Mach-O object or an archive.
            auto object = slice.getAsObjectFile();
            if (object) {
                read(std::move(object));
            } else {
                llvm::consumeError(object.takeError());
                read(slice.getAsArchive());
            }
        }
    } else if (const auto* file = llvm::dyn_cast<llvm::object::SymbolicFile>(&binary)) {
        const auto* object = llvm::dyn_cast<llvm::object::ObjectFile>(file);
        if (llvm::isa<llvm::object::COFFImportFile>(file) || (object != nullptr && !object->isRelocatableObject())) {
            return true;
        }
        for (const llvm::object::BasicSymbolRef& sym : file->symbols()) {
            auto                     flags = sym.getFlags();
            std::string              name;
            llvm::raw_string_ostream os(name);
            if (!flags) {
                llvm::consumeError(flags.takeError());
                complete = false;
            } else if ((*flags & llvm::object::BasicSymbolRef::SF_Global) != 0) {
                if (llvm::Error err = sym.printName(os)) {
                    llvm::consumeError(std::move(err));
                    complete = false;
                } else {
                    // A slim GCC -flto object has this symbol and does not list its functions.
                    complete = complete && !name.ends_with("__gnu_lto_slim");
                    // An ELF name with a version, `f@V` or `f@@V`, is a definition of f.
                    bool defines = (*flags & llvm::object::BasicSymbolRef::SF_Undefined) == 0;
                    // A COFF weak definition and a weak reference are both weak externals,
                    // and only the definition's fallback is in a section.
                    if (const auto* coff = llvm::dyn_cast<llvm::object::COFFObjectFile>(file)) {
                        const llvm::object::COFFSymbolRef symbol = coff->getCOFFSymbol(sym);
                        if (symbol.isWeakExternal()) {
                            auto fallback =
                              coff->getSymbol(symbol.getAux<llvm::object::coff_aux_weak_external>()->TagIndex);
                            defines = fallback && fallback->getSectionNumber() > 0;
                            if (!fallback) {
                                llvm::consumeError(fallback.takeError());
                                complete = false;
                            }
                        }
                    }
                    (defines ? defined : undefined).insert(defines ? name.substr(0, name.find('@')) : name);
                }
            }
        }
    } else {
        complete = false;
    }
    return complete;
}

// The same for the file `path`. One that cannot be opened is left for the link to report.
bool collect_symbols(const std::string& path, std::set<std::string>& defined, std::set<std::string>& undefined) {
    auto buffer = llvm::MemoryBuffer::getFile(path);
    if (!buffer) {
        return true;
    }
    llvm::LLVMContext context;
    auto              binary = llvm::object::createBinary((*buffer)->getMemBufferRef(), &context);
    if (!binary) {
        llvm::consumeError(binary.takeError());
        return false;
    }
    return collect_symbols(**binary, context, defined, undefined);
}

#if defined(__linux__)

// The dynamic linker and C library this process runs with. An executable is
// linked against the same ones, so it runs wherever clotho itself does. Before
// glibc 2.34 the runtime's threads (pthread_create, pthread_join) are in
// libpthread.so.0 and the unwinder's dladdr in libdl.so.2; from 2.34 on those are
// empty stubs, so they are optional.
struct SystemLibs {
    std::string interp;
    std::string libc;
    std::string libm;
    std::string libpthread;
    std::string libdl;
};

int collect_system_libs(dl_phdr_info* info, size_t, void* data) {
    auto*                  libs = static_cast<SystemLibs*>(data);
    const std::string_view name = info->dlpi_name;
    if (name.empty()) {
        // The main program, whose PT_INTERP names the dynamic linker.
        for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
            if (info->dlpi_phdr[i].p_type == PT_INTERP) {
                libs->interp = reinterpret_cast<const char*>(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
            }
        }
    } else if (name.ends_with("/libc.so.6")) {
        libs->libc = name;
    } else if (name.ends_with("/libm.so.6")) {
        libs->libm = name;
    } else if (name.ends_with("/libpthread.so.0")) {
        libs->libpthread = name;
    } else if (name.ends_with("/libdl.so.2")) {
        libs->libdl = name;
    }
    return 0;
}

// For what this process does not have loaded, as a statically linked clotho has
// none of them: the dynamic linker at the path the architecture's ELF ABI fixes,
// and libc.so.6, libm.so.6, libpthread.so.0 and libdl.so.2 from the first standard
// library directory that has them, multiarch first. A library of the wrong architecture
// is lld's to refuse.
void find_system_libs_on_disk(SystemLibs& libs) {
#if defined(__x86_64__)
    constexpr const char* interp    = "/lib64/ld-linux-x86-64.so.2";
    constexpr const char* multiarch = "x86_64-linux-gnu";
#elif defined(__aarch64__)
    constexpr const char* interp    = "/lib/ld-linux-aarch64.so.1";
    constexpr const char* multiarch = "aarch64-linux-gnu";
#endif
    if (libs.interp.empty() && llvm::sys::fs::exists(interp)) {
        libs.interp = interp;
    }
    const std::string dirs[] = { std::string("/lib/") + multiarch,
                                 std::string("/usr/lib/") + multiarch,
                                 "/lib64",
                                 "/usr/lib64",
                                 "/lib",
                                 "/usr/lib" };
    for (const std::string& dir : dirs) {
        if (libs.libc.empty() && llvm::sys::fs::exists(dir + "/libc.so.6")) {
            libs.libc = dir + "/libc.so.6";
        }
        if (libs.libm.empty() && llvm::sys::fs::exists(dir + "/libm.so.6")) {
            libs.libm = dir + "/libm.so.6";
        }
        if (libs.libpthread.empty() && llvm::sys::fs::exists(dir + "/libpthread.so.0")) {
            libs.libpthread = dir + "/libpthread.so.0";
        }
        if (libs.libdl.empty() && llvm::sys::fs::exists(dir + "/libdl.so.2")) {
            libs.libdl = dir + "/libdl.so.2";
        }
    }
}

bool link_host(std::span<const std::string> objects,
               std::span<const std::string> dpi_libs,
               bool                         exports_dpi,
               const std::string&           output,
               const std::string&           scratch) {
#if defined(__x86_64__)
    constexpr const char* emulation = "elf_x86_64";
#elif defined(__aarch64__)
    constexpr const char* emulation = "aarch64linux";
#else
#error "clotho links executables for x86-64 and AArch64 Linux only"
#endif
    SystemLibs libs;
    dl_iterate_phdr(collect_system_libs, &libs);
    find_system_libs_on_disk(libs);
    if (libs.interp.empty() || libs.libc.empty() || libs.libm.empty()) {
        llvm::errs() << "clotho: cannot find the dynamic linker, libc.so.6 or libm.so.6 to link an executable "
                        "against, loaded in clotho or installed where glibc puts them\n";
        return false;
    }

    std::vector<std::string> args = {
        "ld.lld",
        "-m",
        emulation,
        "--hash-style=gnu",
        "--build-id",
        "--eh-frame-hdr",
        // libcrv's archive member asks for libdl and libpthread by name, to be searched
        // for: they are linked by path below.
        "--no-dependent-libraries",
        "-z",
        "relro",
        "-pie",
        "-dynamic-linker",
        libs.interp,
        "-o",
        output,
        kit_path(scratch, "Scrt1.o"),
        kit_path(scratch, "crti.o"),
        kit_path(scratch, "crtbegin.o"),
    };
    args.insert(args.end(), objects.begin(), objects.end());
    for (const std::string& lib : dpi_libs) {
        if (is_shared_library(lib)) {
            args.push_back("-rpath");
            args.push_back(library_dir(lib));
        }
        args.push_back(lib);
    }
    export_c_api(args, dpi_libs);
    if (exports_dpi) {
        // A shared DPI library binds its calls into the design at load time,
        // against the executable's dynamic symbols.
        args.push_back("--export-dynamic");
    }
    args.push_back(kit_path(scratch, "runtime.a"));
    args.push_back("--push-state");
    args.push_back("--as-needed");
    args.push_back(libs.libm);
    if (!libs.libpthread.empty()) {
        args.push_back(libs.libpthread);
    }
    if (!libs.libdl.empty()) {
        args.push_back(libs.libdl);
    }
    args.push_back("--pop-state");
    // libcrv after the C library and compiler-rt, so that those define whatever both
    // do. Its archive member, with the unwinder, is linked only where referred to.
    for (const std::string& file : {
           libs.libc,
           kit_path(scratch, "libc_nonshared.a"),
           kit_path(scratch, "builtins.a"),
           kit_path(scratch, "crv.a"),
           kit_path(scratch, "crtend.o"),
           kit_path(scratch, "crtn.o"),
         }) {
        args.push_back(file);
    }
    return run_lld(args, { lld::Gnu, &lld::elf::link });
}

#elif defined(__APPLE__)

// Whether libSystem, as this machine has it, defines the C symbol `name`.
bool in_libsystem(const std::string& name) {
    if (!name.starts_with("_")) {
        return false;
    }
    void*   address = dlsym(RTLD_DEFAULT, name.c_str() + 1);
    Dl_info info;
    if (address == nullptr || dladdr(address, &info) == 0 || info.dli_fname == nullptr) {
        return false;
    }
    const std::string_view image = info.dli_fname;
    return image.starts_with("/usr/lib/system/") || image.starts_with("/usr/lib/libSystem");
}

// A text stub for libSystem listing exactly the symbols the inputs need from it,
// written instead of taken from an SDK: the executable binds them to
// /usr/lib/libSystem.B.dylib, which re-exports them from its parts. A symbol
// that is in neither the inputs nor libSystem stays undefined, for lld to
// report.
bool write_libsystem_stub(const std::string&              path,
                          const char*                     arch,
                          const std::vector<std::string>& inputs,
                          const std::string&              after) {
    std::set<std::string> defined;
    std::set<std::string> undefined;
    for (const std::string& input : inputs) {
        collect_symbols(input, defined, undefined);
    }
    // `after` is linked after libSystem, so what it defines comes from libSystem
    // where that has it too.
    std::set<std::string> ignored;
    collect_symbols(after, ignored, undefined);
    std::string symbols = "dyld_stub_binder";
    for (const std::string& name : undefined) {
        if (!defined.contains(name) && in_libsystem(name)) {
            symbols += ", ";
            symbols += name;
        }
    }
    std::error_code      ec;
    llvm::raw_fd_ostream os(path, ec, llvm::sys::fs::OF_Text);
    if (ec) {
        llvm::errs() << "clotho: cannot write '" << path << "': " << ec.message() << "\n";
        return false;
    }
    os << "--- !tapi-tbd\n"
       << "tbd-version: 4\n"
       << "targets: [ " << arch << "-macos ]\n"
       << "install-name: '/usr/lib/libSystem.B.dylib'\n"
       << "exports:\n"
       << "  - targets: [ " << arch << "-macos ]\n"
       << "    symbols: [ " << symbols << " ]\n"
       << "...\n";
    return true;
}

bool link_host(std::span<const std::string> objects,
               std::span<const std::string> dpi_libs,
               bool                         exports_dpi,
               const std::string&           output,
               const std::string&           scratch) {
#if defined(__aarch64__)
    constexpr const char* arch = "arm64";
#else
    constexpr const char* arch = "x86_64";
#endif
    // The oldest macOS clotho itself runs on, which the executable then needs.
    const unsigned    min     = __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__;
    const std::string version = std::to_string(min / 10000) + "." + std::to_string(min / 100 % 100);

    std::vector<std::string> inputs(objects.begin(), objects.end());
    for (const std::string& lib : dpi_libs) {
        inputs.push_back(lib);
    }
    inputs.push_back(kit_path(scratch, "runtime.a"));
    inputs.push_back(kit_path(scratch, "builtins.a"));
    const std::string libsystem = kit_path(scratch, "libSystem.tbd");
    const std::string crv       = kit_path(scratch, "crv.a");
    if (!write_libsystem_stub(libsystem, arch, inputs, crv)) {
        return false;
    }

    std::vector<std::string> args = { "ld64.lld", "-arch", arch,  "-platform_version", "macos", version,
                                      version,    "-o",    output };
    for (const std::string& lib : dpi_libs) {
        if (is_shared_library(lib)) {
            args.push_back("-rpath");
            args.push_back(library_dir(lib));
        }
    }
    if (exports_dpi) {
        args.push_back("-export_dynamic");
    }
    args.insert(args.end(), inputs.begin(), inputs.end());
    args.push_back(libsystem);
    args.push_back(crv);
    return run_lld(args, { lld::Darwin, &lld::macho::link });
}

#elif defined(_WIN32)

bool link_host(std::span<const std::string> objects,
               std::span<const std::string> dpi_libs,
               bool                         exports_dpi,
               const std::string&           output,
               const std::string&           scratch) {
#if defined(__aarch64__)
    constexpr const char* emulation = "arm64pe";
#else
    constexpr const char* emulation = "i386pep";
#endif
    std::vector<std::string> args = {
        "ld.lld",
        "-m",
        emulation,
        "-Bdynamic",
        // As CMakeLists.txt gives clotho: the default is 1 MB.
        "--stack=8388608",
        "-o",
        output,
        kit_path(scratch, "crt2.o"),
        kit_path(scratch, "crtbegin.o"),
    };
    args.insert(args.end(), objects.begin(), objects.end());
    export_c_api(args, dpi_libs);
    for (const std::string& lib : dpi_libs) {
        // A DLL resolves its imports when it is built, so it cannot call the design's
        // exported subroutines, whose names libclotho_api.a does not have; an import
        // library stands in for one.
        const bool dll = lib.ends_with(".dll") || lib.ends_with(".dll.a");
        if (dll && exports_dpi) {
            llvm::errs() << "clotho: '" << lib
                         << "' is a DLL, but this design has export \"DPI-C\" functions, which a DLL cannot "
                            "call; give --dpi-lib an object or a static archive\n";
            return false;
        }
        if (lib.ends_with(".dll")) {
            llvm::errs() << "clotho: '" << lib << "' is a DLL; give --dpi-lib its import library (.dll.a)\n";
            return false;
        }
        args.push_back(lib);
    }
    for (const char* name : { "runtime.a",
                              "libmingw32.a",
                              "builtins.a",
                              "libmoldname.a",
                              "libmingwex.a",
                              "libmsvcrt.a",
                              "libadvapi32.a",
                              "libshell32.a",
                              "libuser32.a",
                              "libkernel32.a",
                              "libpsapi.a",
                              "crv.a",
                              "libunwind.a",
                              "libntdll.a",
                              "libuserenv.a",
                              "libws2_32.a",
                              "libdbghelp.a",
                              "libsynchronization.a",
                              "crtend.o" }) {
        args.push_back(kit_path(scratch, name));
    }
    return run_lld(args, { lld::MinGW, &lld::mingw::link });
}

#endif

} // namespace

void warn_c_api_definitions(std::span<const std::string> dpi_libs) {
    for (const std::string& lib : dpi_libs) {
        std::set<std::string> defined;
        std::set<std::string> undefined;
        // A shared library is checked when it is loaded (runtime/DpiCheck.cpp).
        if (!collect_symbols(lib, defined, undefined)) {
            std::fprintf(stderr,
                         "clotho: warning: cannot read all of DPI library '%s' to check it for definitions of "
                         "the simulator's functions\n",
                         lib.c_str());
        }
        for (const std::string_view name : kCApiProvided) {
#if defined(__APPLE__)
            const std::string symbol = "_" + std::string(name);
#else
            const std::string symbol(name);
#endif
            if (defined.contains(symbol)) {
                std::fprintf(stderr, kCApiRedefinedWarning, lib.c_str(), std::string(name).c_str());
            }
        }
    }
}

bool link_executable(std::span<const std::string> objects,
                     std::span<const std::string> dpi_libs,
                     bool                         exports_dpi,
                     const std::string&           output,
                     const std::string&           scratch) {
    return extract_kit(scratch) && link_host(objects, dpi_libs, exports_dpi, output, scratch);
}

} // namespace clotho::link
