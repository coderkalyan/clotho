// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef CLOTHO_SVDPI_H
#define CLOTHO_SVDPI_H

// DPI-C helper API (IEEE 1800-2023 Annex H) — the subset Clotho's runtime
// implements: the canonical value types, the packed-vector bit/part-select
// accessors, the single-instance scope API, and the 1-D open-array accessors. The
// other functions of Annex I, such as the disable API and svGetCallerInfo, are not yet
// provided; calling one is an unresolved-symbol error, from the JIT or from the
// system's loader. Any conforming svdpi.h is equally usable — these signatures are
// standardized.
//
// Compile DPI C against this header (or any svdpi.h) and pass the object, archive or
// shared library with `--dpi-lib`; in each the accessors resolve to the Clotho
// runtime (src/runtime/CApi.def lists them). Their names are the simulator's: C code
// and `export "DPI-C"` may not define them (docs/lrm/1016.md). A Windows DLL links
// libclotho_api.a, which Clotho ships in lib/, to call them. The accessors operate
// purely on the canonical layout, which is exactly what Clotho marshals for `bit[N]` /
// `logic[N]` DPI arguments.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Scalar logic values (svLogic).
#define sv_0 0
#define sv_1 1
#define sv_z 2
#define sv_x 3

typedef uint8_t  svScalar;
typedef svScalar svBit;   // 0 / 1
typedef svScalar svLogic; // 0 / 1 / 2 (Z) / 3 (X)

// 4-state packed-array chunk: aval = value-or-X bit, bval = unknown (X or Z) bit.
// Per bit: 0=(0,0) 1=(1,0) Z=(0,1) X=(1,1). Aliased to VPI's vecval so it does not
// conflict with a vpi_user.h that defines the same struct.
#ifndef VPI_VECVAL
#define VPI_VECVAL
typedef struct t_vpi_vecval {
    uint32_t aval;
    uint32_t bval;
} s_vpi_vecval, *p_vpi_vecval;
#endif
typedef s_vpi_vecval svLogicVecVal;
typedef uint32_t     svBitVecVal; // 2-state packed-array chunk

typedef void* svScope;
typedef void* svOpenArrayHandle;

// The implemented DPI standard version.
const char* svDpiVersion(void);

// Scope (LRM 35.5.3). Clotho registers a scope for every top, for every instance or
// generate block that exports a subroutine or declares a `context` import, and for
// every package or `$unit` that does, each carrying its hierarchical name and a per-key
// user-data map; svGetScopeFromName resolves any of them. svGetScope returns the active
// scope (the declaration scope of the context import currently running), defaulting to
// the first top; svSetScope swaps it (returns the previous), and an export several
// scopes share runs in the scope that is active when C calls it.
svScope     svGetScope(void);
svScope     svSetScope(const svScope scope);
const char* svGetNameFromScope(const svScope scope);
svScope     svGetScopeFromName(const char* scopeName);
int         svPutUserData(const svScope scope, void* userKey, void* userData);
void*       svGetUserData(const svScope scope, void* userKey);

// Open arrays (LRM 35.5.6.2). A formal with an unsized `[]` dimension arrives as
// an svOpenArrayHandle whose bounds come from the actual at each call. Dimension
// `d` 0 is the packed part of an element, [width-1:0]; d == 1 is the unpacked
// dimension (a 1-D array is the only form supported).
int   svDimensions(const svOpenArrayHandle h);
int   svSize(const svOpenArrayHandle h, int d);
int   svLeft(const svOpenArrayHandle h, int d);
int   svRight(const svOpenArrayHandle h, int d);
int   svLow(const svOpenArrayHandle h, int d);
int   svHigh(const svOpenArrayHandle h, int d);
int   svIncrement(const svOpenArrayHandle h, int d);
int   svSizeOfArray(const svOpenArrayHandle h);
// Pointer to the element storage (valid for a C-layout element: named scalars) /
// to one element by its SV index.
void* svGetArrayPtr(const svOpenArrayHandle h);
void* svGetArrElemPtr1(const svOpenArrayHandle h, int indx1);
// Copy an element to/from a caller vecval (for packed bit/logic elements).
void svGetBitArrElem1VecVal(svBitVecVal* value, const svOpenArrayHandle h, int indx1);
void svPutBitArrElem1VecVal(const svOpenArrayHandle h, svBitVecVal* value, int indx1);
void svGetLogicArrElem1VecVal(svLogicVecVal* value, const svOpenArrayHandle h, int indx1);
void svPutLogicArrElem1VecVal(const svOpenArrayHandle h, svLogicVecVal* value, int indx1);

// Bit-select: read/write bit `i` of a packed vector.
svBit   svGetBitselBit(const svBitVecVal* s, int i);
svLogic svGetBitselLogic(const svLogicVecVal* s, int i);
void    svPutBitselBit(svBitVecVal* d, int i, svBit s);
void    svPutBitselLogic(svLogicVecVal* d, int i, svLogic s);

// Part-select: a `w`-bit slice starting at bit `i`. Get copies s[i +: w] into the
// low `w` bits of *d; put writes the low `w` bits of `s` (one word, w <= 32) into
// *d at bit `i`.
void svGetPartselBit(svBitVecVal* d, const svBitVecVal* s, int i, int w);
void svGetPartselLogic(svLogicVecVal* d, const svLogicVecVal* s, int i, int w);
void svPutPartselBit(svBitVecVal* d, const svBitVecVal s, int i, int w);
void svPutPartselLogic(svLogicVecVal* d, const svLogicVecVal s, int i, int w);

#ifdef __cplusplus
}
#endif

#endif // CLOTHO_SVDPI_H
