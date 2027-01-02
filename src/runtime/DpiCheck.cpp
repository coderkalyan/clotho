// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The warning for a DPI library that defines a function with a name of the runtime's C API
// (CApi.def), which the LRM leaves to the simulator (docs/lrm/1016.md): the platform's
// loader decides which of the two a call reaches. The loaded libraries are asked, so that
// one another depends on or loaded at startup is seen like one given as --dpi-lib. One
// that C code opens later is not. In its own file, so that only an executable with DPI
// libraries links it.

#include "CApi.h"
#include "Runtime.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <psapi.h>
#else
#include <dlfcn.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <link.h>
#endif
#endif

namespace {

void warn(const char* library, const char* name) {
    std::fprintf(stderr,
                 "clotho: warning: DPI library '%s' defines '%s', a function the simulator provides (svdpi.h); "
                 "a call to it may reach either one, with a wrong result or a crash\n",
                 library,
                 name);
}

#if !defined(_WIN32)
// Warn for the names that the loaded library `path` itself defines.
void check_library(const char* path) {
    void* const library = dlopen(path, RTLD_LAZY | RTLD_NOLOAD);
    if (library == nullptr) {
        return;
    }
    for (const std::string_view symbol : clotho::kCApiProvided) {
        const char* const name = symbol.data(); // a literal, so terminated
        // dlsym also searches what the library depends on.
        void* const function = dlsym(library, name);
        Dl_info     info;
        if (function != nullptr && dladdr(function, &info) != 0 && info.dli_fname != nullptr &&
            std::string_view(info.dli_fname) == path) {
            warn(path, name);
        }
    }
    dlclose(library);
}
#endif

} // namespace

#if defined(_WIN32)

extern "C" void rt_svdpi_check_libraries() {
    const HANDLE process = GetCurrentProcess();
    DWORD        bytes   = 0;
    if (!EnumProcessModules(process, nullptr, 0, &bytes)) {
        return;
    }
    std::vector<HMODULE> modules(bytes / sizeof(HMODULE));
    if (!EnumProcessModules(process, modules.data(), bytes, &bytes)) {
        return;
    }
    const HMODULE program = GetModuleHandleW(nullptr);
    for (const HMODULE module : modules) {
        if (module == program) {
            continue;
        }
        for (const std::string_view symbol : clotho::kCApiProvided) {
            const char* const name = symbol.data(); // a literal, so terminated
            // A linker does not export from a DLL the functions it took from
            // libclotho_api.a, so one that is exported is the DLL's own.
            if (GetProcAddress(module, name) == nullptr) {
                continue;
            }
            char path[MAX_PATH] = "?";
            GetModuleFileNameA(module, path, MAX_PATH);
            warn(path, name);
        }
    }
}

#elif defined(__APPLE__)

extern "C" void rt_svdpi_check_libraries() {
    // Image 0 is the program, and the system's libraries are not DPI libraries.
    for (uint32_t i = 1; i < _dyld_image_count(); ++i) {
        const char* const      name = _dyld_get_image_name(i);
        const std::string_view path = name;
        if (!path.starts_with("/usr/lib/") && !path.starts_with("/System/")) {
            check_library(name);
        }
    }
}

#else

extern "C" void rt_svdpi_check_libraries() {
    // Collected first: dlopen under dl_iterate_phdr's lock can deadlock.
    std::vector<std::string> paths;
    dl_iterate_phdr(
      [](dl_phdr_info* info, size_t, void* out) {
          // The program itself has no name.
          if (info->dlpi_name[0] != '\0') {
              static_cast<std::vector<std::string>*>(out)->emplace_back(info->dlpi_name);
          }
          return 0;
      },
      &paths);
    for (const std::string& path : paths) {
        check_library(path.c_str());
    }
}

#endif
