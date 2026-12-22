// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The runtime functions the backend can link into a design, as the one file CMakeLists
// compiles to bitcode (with CLOTHO_BITCODE_IMAGE defined). It includes only the runtime's C
// headers and the C library, so the bitcode names no C++ library symbol.

#include "AssocKey.cpp"
#include "Queue.cpp"
