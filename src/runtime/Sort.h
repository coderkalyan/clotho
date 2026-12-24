// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The order of the array method `sort` (LRM 7.12.2).

#pragma once

#include "Runtime.h"
#include "Sequence.h"

namespace rt_internal {

// Put `elems` in the order of `keys`, where the key at each position belongs to the element
// at that position; the two can be the same sequence. `key` says what a key is. Elements
// whose keys are equal stay in the order they are in.
//
// Moves whole slots and copies no element. An element past the last key keeps its place, and
// a key past the last element is not used.
void sort_elements(Sequence elems, Sequence keys, const rt_scalar& key, bool descending, const rt_alloc_site* site);

} // namespace rt_internal
