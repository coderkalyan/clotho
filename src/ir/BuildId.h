#pragma once

#include <string>

namespace clotho::ir {

// Identifies the code of this process that compiles designs, Clotho's and LLVM's: the build ID
// that the linker computed from the contents of the executable, and of LLVM's library if that
// is a separate one. Two builds that differ in any code or constant have different ones, also
// where `clotho --version` is the same. Empty if a file has no build ID, or if LLVM is split
// into several shared libraries.
std::string build_id();

} // namespace clotho::ir
