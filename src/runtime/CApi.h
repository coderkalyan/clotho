#pragma once

// The names of the runtime's C API (CApi.def), for code that goes through them.

#include <string_view>

namespace clotho {

// The functions the runtime provides.
inline constexpr std::string_view kCApiProvided[] = {
#define CLOTHO_C_API(name) #name,
#include "CApi.def"
#undef CLOTHO_C_API
};

// Every name that is the simulator's, whether or not the runtime provides it.
inline constexpr std::string_view kCApiNames[] = {
#define CLOTHO_C_API(name) #name,
#define CLOTHO_C_API_RESERVED(name) #name,
#include "CApi.def"
#undef CLOTHO_C_API
};

// The warning for a DPI library that defines one of the provided names (docs/lrm/1016.md):
// a format that takes the library and the name.
inline constexpr const char* kCApiRedefinedWarning =
  "clotho: warning: DPI library '%s' defines '%s', a function the simulator provides (svdpi.h); a call to "
  "it may reach either one, with a wrong result or a crash\n";

} // namespace clotho
