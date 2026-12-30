#include "BuildId.h"

#include <cstdint>
#include <cstring>

#include <llvm/Support/CommandLine.h>

#if defined(__linux__)
#include <elf.h>
#include <link.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#include <mach-o/loader.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace clotho::ir {

namespace {

// The build ID of the executable or shared library that `address` is in, or "".
#if defined(__linux__)

struct Search {
    uintptr_t   address;
    std::string id;
};

int search_file(dl_phdr_info* file, size_t, void* arg) {
    auto&      search = *static_cast<Search*>(arg);
    bool       holds  = false;
    const auto start  = [&](const ElfW(Phdr) & segment) { return file->dlpi_addr + segment.p_vaddr; };
    for (int i = 0; i < file->dlpi_phnum; ++i) {
        const ElfW(Phdr)& segment = file->dlpi_phdr[i];
        holds |= segment.p_type == PT_LOAD && search.address - start(segment) < segment.p_memsz;
    }
    if (!holds) {
        return 0;
    }
    for (int i = 0; i < file->dlpi_phnum; ++i) {
        const ElfW(Phdr)& segment = file->dlpi_phdr[i];
        if (segment.p_type != PT_NOTE) {
            continue;
        }
        const size_t align = segment.p_align == 8 ? 8 : 4;
        const auto   round = [&](size_t n) { return (n + align - 1) / align * align; };
        const char*  at    = reinterpret_cast<const char*>(start(segment));
        const char*  end   = at + segment.p_memsz;
        while (static_cast<size_t>(end - at) >= sizeof(ElfW(Nhdr))) {
            ElfW(Nhdr) note;
            std::memcpy(&note, at, sizeof(note));
            const size_t name = sizeof(note);
            const size_t desc = round(name + note.n_namesz);
            const size_t next = round(desc + note.n_descsz);
            if (next > static_cast<size_t>(end - at)) {
                break;
            }
            if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 && std::memcmp(at + name, "GNU", 4) == 0) {
                search.id.assign(at + desc, note.n_descsz);
                return 1;
            }
            at += next;
        }
    }
    return 1;
}

std::string id_of_file_with(const void* address) {
    Search search{ .address = reinterpret_cast<uintptr_t>(address), .id = {} };
    dl_iterate_phdr(search_file, &search);
    return search.id;
}

#elif defined(__APPLE__)

std::string id_of_file_with(const void* address) {
    Dl_info info;
    if (dladdr(address, &info) == 0) {
        return {};
    }
    const auto* const header = static_cast<const mach_header_64*>(info.dli_fbase);
    const char*       at     = reinterpret_cast<const char*>(header + 1);
    for (uint32_t i = 0; i < header->ncmds; ++i) {
        const auto* const command = reinterpret_cast<const load_command*>(at);
        if (command->cmd == LC_UUID) {
            const auto* const uuid = reinterpret_cast<const uuid_command*>(at);
            return { reinterpret_cast<const char*>(uuid->uuid), sizeof(uuid->uuid) };
        }
        at += command->cmdsize;
    }
    return {};
}

#elif defined(_WIN32)

std::string id_of_file_with(const void* address) {
    HMODULE module = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(address),
                           &module) == 0) {
        return {};
    }
    const char* const base = reinterpret_cast<const char*>(module);
    const auto* const dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* const nt   = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const auto&       dir  = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const auto* const entries = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(base + dir.VirtualAddress);
    for (size_t i = 0; i < dir.Size / sizeof(IMAGE_DEBUG_DIRECTORY); ++i) {
        // A CodeView record: "RSDS", then the build ID as a GUID.
        constexpr size_t  signature = 4;
        constexpr size_t  guid      = 16;
        const char* const record    = base + entries[i].AddressOfRawData;
        if (entries[i].Type == IMAGE_DEBUG_TYPE_CODEVIEW && entries[i].AddressOfRawData != 0 &&
            entries[i].SizeOfData >= signature + guid && std::memcmp(record, "RSDS", signature) == 0) {
            return { record + signature, guid };
        }
    }
    return {};
}

#else

std::string id_of_file_with(const void*) {
    return {};
}

#endif

} // namespace

std::string build_id() {
#if defined(CLOTHO_LLVM_SPLIT)
    return {};
#else
    const std::string clotho = id_of_file_with(reinterpret_cast<const void*>(&build_id));
    // An object that LLVM made, since the address of one of its functions can be that of a
    // stub in the executable. Every LLVM with a register allocator has this option.
    const std::string llvm = id_of_file_with(llvm::cl::getRegisteredOptions().lookup("optimize-regalloc"));
    if (clotho.empty() || llvm.empty()) {
        return {};
    }
    return clotho + llvm;
#endif
}

} // namespace clotho::ir
