
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

uint32_t Emitter::dpi_nchunks(uint32_t w) {
    return (w + 31) / 32;
}

llvm::Value* BodyEmitter::dpi_spill_words(llvm::Value* plane, uint32_t nchunks) {
    auto* bufty = int_ty(nchunks * 32);
    auto* buf   = entry_alloca(bufty, "dpi.words");
    b_.CreateStore(b_.CreateZExtOrTrunc(plane, bufty), buf);
    return buf;
}

llvm::Value* BodyEmitter::dpi_load_words(llvm::Value* buf, uint32_t nchunks, uint32_t w) {
    return b_.CreateTrunc(b_.CreateLoad(int_ty(nchunks * 32), buf), int_ty(w));
}

llvm::Value* BodyEmitter::dpi_vec_alloca(DpiCType ct, uint32_t nchunks) {
    return entry_alloca(int_ty((ct == DpiCType::BitVec ? 1u : 2u) * nchunks * 32), "dpi.vec");
}

void BodyEmitter::dpi_vec_copyin(DpiCType ct, Plane pl, bool four, uint32_t w, llvm::Value* scratch) {
    const uint32_t nc = dpi_nchunks(w);
    if (ct == DpiCType::BitVec) {
        b_.CreateStore(b_.CreateZExtOrTrunc(must_of(pl, four), int_ty(nc * 32)), scratch);
        return;
    }
    llvm::Value* zv = (!four || pl.z == nullptr) ? zero(w) : pl.z;
    b_.CreateCall(RUNTIME_FN(rt_dpi_pack_logicvec), { dpi_spill_words(must_of(pl, four), nc),
                                            dpi_spill_words(may_of(pl, four), nc),
                                            dpi_spill_words(zv, nc), b_.getInt32(nc), scratch });
}

Plane BodyEmitter::dpi_vec_copyout(DpiCType ct, llvm::Value* scratch, uint32_t w) {
    const uint32_t nc = dpi_nchunks(w);
    if (ct == DpiCType::BitVec) {
        return two_val(dpi_load_words(scratch, nc, w));
    }
    llvm::Value* must = entry_alloca(int_ty(nc * 32), "dpi.must");
    llvm::Value* may  = entry_alloca(int_ty(nc * 32), "dpi.may");
    llvm::Value* zv   = entry_alloca(int_ty(nc * 32), "dpi.z");
    b_.CreateCall(RUNTIME_FN(rt_dpi_unpack_logicvec), { scratch, b_.getInt32(nc), must, may, zv });
    return packed(dpi_load_words(must, nc, w), dpi_load_words(may, nc, w),
                  dpi_load_words(zv, nc, w));
}

llvm::Value* BodyEmitter::dpi_oa_buf_elem(llvm::Value* buf, uint32_t total, bool is_logic, llvm::Value* flat) {
    auto* i32   = b_.getInt32Ty();
    auto* elem  = is_logic ? static_cast<llvm::Type*>(llvm::StructType::get(ctx_, { i32, i32 }))
                           : static_cast<llvm::Type*>(i32);
    auto* arrty = llvm::ArrayType::get(elem, total);
    return b_.CreateInBoundsGEP(arrty, buf, { b_.getInt32(0), flat });
}

void BodyEmitter::emit_dpi_oa_pack_ir(llvm::Value*      storage,
                                      llvm::Value*      buf,
                                      llvm::StructType* slot,
                                      uint32_t          n,
                                      uint32_t          ew,
                                      uint32_t          nch,
                                      bool              has_z,
                                      bool              is_logic,
                                      bool              reverse) {
    auto* iW    = int_ty(ew);
    auto* i32   = b_.getInt32Ty();
    auto* arrty = llvm::ArrayType::get(slot, n);
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "oapk.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "oapk.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "oapk.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* k = b_.CreatePHI(i32, 2);
    k->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(k, b_.getInt32(n)), body, done);
    b_.SetInsertPoint(body);

    auto*        slotptr = b_.CreateInBoundsGEP(arrty, storage, { b_.getInt32(0), k });
    llvm::Value* aval    = nullptr; // iW: value-or-X
    llvm::Value* bval    = nullptr; // iW: X-or-Z (null for 2-state)
    if (is_logic) {
        auto* i2w  = int_ty(2 * ew);
        auto*        mm = b_.CreateLoad(i2w, b_.CreateStructGEP(slot, slotptr, 0));
        llvm::Value* z  = has_z ? static_cast<llvm::Value*>(
                                    b_.CreateLoad(iW, b_.CreateStructGEP(slot, slotptr, 1)))
                                : static_cast<llvm::Value*>(llvm::ConstantInt::get(iW, 0));
        auto* must = b_.CreateTrunc(mm, iW);
        auto* may  = b_.CreateTrunc(b_.CreateLShr(mm, llvm::ConstantInt::get(i2w, ew)), iW);
        aval       = b_.CreateAnd(may, b_.CreateNot(z));
        bval       = b_.CreateXor(must, may);
    } else {
        auto* raw = b_.CreateLoad(slot->getElementType(0), b_.CreateStructGEP(slot, slotptr, 0));
        aval      = b_.CreateZExtOrTrunc(raw, iW);
    }
    auto* pos  = reverse ? b_.CreateSub(b_.getInt32(n - 1), k) : k; // C index (H.7.3)
    auto* base = b_.CreateMul(pos, b_.getInt32(nch));
    for (uint32_t c = 0; c < nch; ++c) {
        auto* flat  = b_.CreateAdd(base, b_.getInt32(c));
        auto* eptr  = dpi_oa_buf_elem(buf, n * nch, is_logic, flat);
        auto* shamt = llvm::ConstantInt::get(iW, 32u * c); // 32c < ew, never poison
        // ZExtOrTrunc because iW may be narrower than i32.
        auto* ac    = b_.CreateZExtOrTrunc(b_.CreateLShr(aval, shamt), i32);
        if (is_logic) {
            auto* i32x2 = llvm::StructType::get(ctx_, { i32, i32 });
            auto* bc    = b_.CreateZExtOrTrunc(b_.CreateLShr(bval, shamt), i32);
            b_.CreateStore(ac, b_.CreateStructGEP(i32x2, eptr, 0));
            b_.CreateStore(bc, b_.CreateStructGEP(i32x2, eptr, 1));
        } else {
            b_.CreateStore(ac, eptr);
        }
    }
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);
}

void BodyEmitter::emit_dpi_oa_unpack_ir(llvm::Value*      buf,
                                        llvm::Value*      storage,
                                        llvm::StructType* slot,
                                        uint32_t          n,
                                        uint32_t          ew,
                                        uint32_t          nch,
                                        bool              has_z,
                                        bool              is_logic,
                                        bool              reverse) {
    auto* iW    = int_ty(ew);
    auto* i32   = b_.getInt32Ty();
    auto* arrty = llvm::ArrayType::get(slot, n);
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "oaupk.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "oaupk.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "oaupk.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* k = b_.CreatePHI(i32, 2);
    k->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(k, b_.getInt32(n)), body, done);
    b_.SetInsertPoint(body);

    auto*        i32x2 = llvm::StructType::get(ctx_, { i32, i32 });
    auto*        pos   = reverse ? b_.CreateSub(b_.getInt32(n - 1), k) : k; // C index (H.7.3)
    auto*        base  = b_.CreateMul(pos, b_.getInt32(nch));
    llvm::Value* aval  = llvm::ConstantInt::get(iW, 0);
    llvm::Value* bval  = llvm::ConstantInt::get(iW, 0);
    for (uint32_t c = 0; c < nch; ++c) {
        auto* flat  = b_.CreateAdd(base, b_.getInt32(c));
        auto* eptr  = dpi_oa_buf_elem(buf, n * nch, is_logic, flat);
        auto* shamt = llvm::ConstantInt::get(iW, 32u * c);
        auto* ac    = is_logic ? b_.CreateLoad(i32, b_.CreateStructGEP(i32x2, eptr, 0))
                               : b_.CreateLoad(i32, eptr);
        // ZExtOrTrunc because iW may be narrower than i32.
        aval = b_.CreateOr(aval, b_.CreateShl(b_.CreateZExtOrTrunc(ac, iW), shamt));
        if (is_logic) {
            auto* bc = b_.CreateLoad(i32, b_.CreateStructGEP(i32x2, eptr, 1));
            bval     = b_.CreateOr(bval, b_.CreateShl(b_.CreateZExtOrTrunc(bc, iW), shamt));
        }
    }
    auto* slotptr = b_.CreateInBoundsGEP(arrty, storage, { b_.getInt32(0), k });
    if (is_logic) {
        auto* i2w  = int_ty(2 * ew);
        auto* must = b_.CreateAnd(aval, b_.CreateNot(bval));
        auto* may  = b_.CreateOr(aval, bval);
        auto* mm   = b_.CreateOr(b_.CreateZExt(must, i2w),
                                 b_.CreateShl(b_.CreateZExt(may, i2w), llvm::ConstantInt::get(i2w, ew)));
        b_.CreateStore(mm, b_.CreateStructGEP(slot, slotptr, 0));
        if (has_z) {
            auto* z = b_.CreateAnd(bval, b_.CreateNot(aval));
            b_.CreateStore(z, b_.CreateStructGEP(slot, slotptr, 1));
        }
    } else {
        b_.CreateStore(b_.CreateZExtOrTrunc(aval, slot->getElementType(0)),
                       b_.CreateStructGEP(slot, slotptr, 0));
    }
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);
}

llvm::Value* BodyEmitter::emit_svopen(llvm::Value* data,
                                  llvm::Value* left,
                                  llvm::Value* right,
                                  llvm::Value* nelem,
                                  llvm::Value* elem_bytes,
                                  llvm::Value* ew,
                                  llvm::Value* is_logic) {
    auto* ty   = rt_svopen_ty();
    auto* desc = entry_alloca(ty, "dpi.oa.desc");
    b_.CreateStore(data, b_.CreateStructGEP(ty, desc, 0));
    b_.CreateStore(left, b_.CreateStructGEP(ty, desc, 1));
    b_.CreateStore(right, b_.CreateStructGEP(ty, desc, 2));
    b_.CreateStore(nelem, b_.CreateStructGEP(ty, desc, 3));
    b_.CreateStore(elem_bytes, b_.CreateStructGEP(ty, desc, 4));
    b_.CreateStore(ew, b_.CreateStructGEP(ty, desc, 5));
    b_.CreateStore(is_logic, b_.CreateStructGEP(ty, desc, 6));
    return desc;
}

// Keeps what waits on `actual` from being woken where C writes nothing: a copy of its
// `bytes` at `data` from before the call, to compare with when C returns (LRM 9.4.2).
BodyEmitter::OaWriteBack BodyEmitter::dpi_oa_written(const LValue& actual, llvm::Value* data, llvm::Value* bytes) {
    OaWriteBack back{ .actual = actual, .data = data, .bytes = bytes };
    if (write_wakes(actual)) {
        // The copy is as large as the array, too large for the stack of a function.
        back.old = b_.CreateCall(RUNTIME_FN(rt_dpi_oa_alloc), { bytes }, "dpi.oa.old");
        b_.CreateMemCpy(*back.old, llvm::MaybeAlign(), data, llvm::MaybeAlign(), bytes);
    }
    return back;
}

// The C copy of an array's elements is as large as the array, which is too large for the stack
// of a function. It is allocated on the heap, and lower_dpi_call frees it when the call returns.
llvm::Value* BodyEmitter::dpi_oa_heap_buf(uint64_t bytes, std::vector<llvm::Value*>& heap) {
    llvm::Value* buf = b_.CreateCall(RUNTIME_FN(rt_dpi_oa_alloc), { b_.getInt64(bytes) }, "dpi.oa.buf");
    heap.push_back(buf);
    return buf;
}

// LRM 7.5, 7.7. Empty array yields right == -1; C callers must use svSize. Dynamic arrays
// are zero-copy; queues are flattened into a heap buffer freed after the call.
llvm::Value* BodyEmitter::build_dpi_dynarray_desc(const LValue&              lv,
                                                  DpiCType                   elem_ct,
                                                  ArgDir                     dir,
                                                  std::vector<OaWriteBack>&  backs,
                                                  std::vector<llvm::Value*>& heap) {
    const DynElem      e        = design_.dynarr_elem(lv.type);
    const bool         is_queue = std::get<Type>(mod_.pool.get(lv.type)).kind == Type::Kind::Queue;
    llvm::Value* const handle =
      container_ptr(lv, lv.type, is_queue && dir != ArgDir::In ? HandleUse::Mutate : HandleUse::Read);
    const SequenceFields seq  = load_sequence(handle, lv.type);
    llvm::Value* const   len  = b_.CreateZExtOrTrunc(seq.len, b_.getInt32Ty());
    const uint32_t       ew   = e.width;
    const uint32_t       eb   = ew / 8;
    llvm::Value*         data = seq.data;
    if (is_queue) {
        data = b_.CreateCall(RUNTIME_FN(rt_dpi_oa_queue_pack), { handle, b_.getInt32(eb) }, "dpi.oa.qbuf");
        heap.push_back(data);
        if (dir != ArgDir::In) {
            OaWriteBack back = dpi_oa_written(lv, data, b_.CreateMul(seq.len, b_.getInt64(eb)));
            back.marshal     = OaMarshal{ data, nullptr, ew, 0, 0, false, false, false, true, handle };
            backs.push_back(back);
        }
    } else if (dir != ArgDir::In) {
        backs.push_back(dpi_oa_written(lv, seq.data, b_.CreateMul(seq.len, b_.getInt64(eb))));
    }
    return emit_svopen(data,
                       b_.getInt32(0),
                       b_.CreateSub(len, b_.getInt32(1)),
                       len,
                       b_.getInt32(eb),
                       b_.getInt32(ew),
                       b_.getInt32(0));
}

// LRM 35.5.6.1. Named-scalar arrays are zero-copy; packed arrays marshal via svVecVal. `a` is
// the storage lowering handed the call: a whole variable or a temporary.
llvm::Value* BodyEmitter::build_dpi_open_array_desc(Index                      a,
                                                    DpiCType                   elem_ct,
                                                    ArgDir                     dir,
                                                    bool                       allow_zero_copy,
                                                    std::vector<OaWriteBack>&  backs,
                                                    std::vector<llvm::Value*>& heap) {
    const LValue lv = place(a, arg_access(dir)).unguarded();
    const Ref    arr_ref = dpi_actual_type(*ir_, a, lv.type);
    if (const auto refusal = dpi_open_array_refusal(mod_.pool, arr_ref, elem_ct)) {
        internal_error("internal: " + refusal->message);
    }
    const Type& at = std::get<Type>(mod_.pool.get(arr_ref));
    if (at.kind == Type::Kind::DynArray || at.kind == Type::Kind::Queue) {
        // LRM 7.5, 7.7. Packed dynamic arrays and queues are not yet supported.
        return build_dpi_dynarray_desc(lv, elem_ct, dir, backs, heap);
    }
    if (at.kind != Type::Kind::UnpackedArray) {
        internal_error("internal: DPI open-array actual is not an unpacked array, dynamic array, or queue");
    }
    const uint32_t n     = array_dim(at);
    const int32_t  left  = static_cast<int32_t>(at.left);
    const int32_t  right = static_cast<int32_t>(at.right);
    // `at` is a slice's type for a slice actual, which gives its bounds. The layout of the
    // elements is the storage's: a slice type is not known to be never z where the array is.
    const LeafShape leaf    = design_.leaf_shape(std::get<Type>(mod_.pool.get(lv.type)).element);
    const uint32_t  ew   = leaf.width;     // element bit width
    const uint32_t  nch  = (ew + 31) / 32; // svVecVal words per marshalled element
    const bool      pack_in = dir != ArgDir::Out; // input / inout read the actual
    // A descending range is laid out from its lowest index up (H.7.3), so C reads storage in reverse.
    const bool reverse = at.left > at.right;

    llvm::StructType* slot   = leaf.slot_ty;
    const auto        stride = static_cast<uint32_t>(layout_of(slot).extent().bytes);

    llvm::Value*             storage = slot_ptr(lv);
    std::optional<OaMarshal> marshal; // the C copy, when that is not `storage` itself
    llvm::Value* data;
    uint32_t     elem_bytes;
    uint32_t     is_logic;
    switch (elem_ct) {
        case DpiCType::Byte:
        case DpiCType::Shortint:
        case DpiCType::Int:
        case DpiCType::Longint: {
            if (allow_zero_copy && !reverse && !leaf.four_state && stride == ew / 8) {
                data       = storage;
                elem_bytes = ew / 8;
                is_logic   = 0;
                break;
            }
            // A named scalar is its C type, so its copy keeps ew/8 bytes an element.
            if (leaf.four_state || stride != ew / 8) {
                internal_error("internal: DPI open-array named scalar has a non-C layout");
            }
            const uint64_t bytes = static_cast<uint64_t>(n) * (ew / 8);
            auto*          buf   = dpi_oa_heap_buf(bytes, heap);
            if (pack_in) {
                if (reverse) {
                    b_.CreateCall(
                      RUNTIME_FN(rt_dpi_oa_reverse_copy),
                      { buf, b_.getInt32(ew / 8), storage, b_.getInt32(stride), b_.getInt32(n), b_.getInt32(ew / 8) });
                } else {
                    b_.CreateMemCpy(buf, llvm::MaybeAlign(), storage, llvm::MaybeAlign(), b_.getInt64(bytes));
                }
            }
            marshal    = OaMarshal{ buf, slot, ew, n, nch, false, false, reverse, true };
            data       = buf;
            elem_bytes = ew / 8;
            is_logic   = 0;
            break;
        }
        case DpiCType::BitVec: {
            auto* buf = dpi_oa_heap_buf(static_cast<uint64_t>(n) * nch * 4, heap);
            if (pack_in) {
                emit_dpi_oa_pack_ir(storage, buf, slot, n, ew, nch, /*has_z=*/false, /*is_logic=*/false, reverse);
            }
            marshal    = OaMarshal{ buf, slot, ew, n, nch, false, false, reverse, false };
            data       = buf;
            elem_bytes = 4 * nch; // svBitVecVal[nch]
            is_logic   = 0;
            break;
        }
        case DpiCType::LogicVec: {
            auto* buf = dpi_oa_heap_buf(static_cast<uint64_t>(n) * nch * 8, heap);
            if (pack_in) {
                emit_dpi_oa_pack_ir(storage, buf, slot, n, ew, nch, leaf.has_z, /*is_logic=*/true, reverse);
            }
            marshal    = OaMarshal{ buf, slot, ew, n, nch, leaf.has_z, true, reverse, false };
            data       = buf;
            elem_bytes = 8 * nch; // svLogicVecVal[nch] {aval,bval}
            is_logic   = 1;
            break;
        }
        default:
            internal_error("internal: bad DPI open-array element ctype");
    }

    if (dir != ArgDir::In) {
        OaWriteBack back = dpi_oa_written(lv, storage, b_.getInt64(static_cast<uint64_t>(n) * stride));
        back.leaves      = n;
        back.marshal     = marshal;
        backs.push_back(back);
    }
    return emit_svopen(data, b_.getInt32(static_cast<uint32_t>(left)),
                       b_.getInt32(static_cast<uint32_t>(right)), b_.getInt32(n),
                       b_.getInt32(elem_bytes), b_.getInt32(ew), b_.getInt32(is_logic));
}

llvm::GlobalVariable* DesignEmitter::dpi_caller_gv(llvm::GlobalVariable*& slot, llvm::Type* ty, const char* name) {
    if (slot == nullptr) {
        slot = new llvm::GlobalVariable(root_env_.llmod, ty, false, llvm::GlobalValue::InternalLinkage,
                                        llvm::Constant::getNullValue(ty), name);
    }
    return sym(slot);
}

llvm::GlobalVariable* DesignEmitter::dpi_in_task_gv() {
    return dpi_caller_gv(decls_.dpi_in_task_gv, b_.getInt8Ty(), "clotho.dpi.in_import_task");
}

llvm::GlobalVariable* DesignEmitter::dpi_caller_proc_gv() {
    return dpi_caller_gv(decls_.dpi_caller_proc_gv, raw_ptr_ty(), "clotho.dpi.caller_proc");
}

llvm::GlobalVariable* DesignEmitter::dpi_caller_home_gv() {
    return dpi_caller_gv(decls_.dpi_caller_home_gv, b_.getInt8Ty(), "clotho.dpi.caller_home");
}

llvm::GlobalVariable* DesignEmitter::dpi_caller_rng_gv() {
    return dpi_caller_gv(decls_.dpi_caller_rng_gv, raw_ptr_ty(), "clotho.dpi.caller_rng");
}

// LRM 35.8.
BodyEmitter::DpiCallerSave BodyEmitter::dpi_publish_caller() {
    DpiCallerSave saved;
    auto* i8 = b_.getInt8Ty();
    saved.in_task = b_.CreateLoad(i8, design_.dpi_in_task_gv(), "dpi.in_task.save");
    b_.CreateStore(b_.getInt8(1), design_.dpi_in_task_gv());
    if (design_.design_uses_process_) {
        // LRM 9.7.
        saved.proc = b_.CreateLoad(raw_ptr_ty(), design_.dpi_caller_proc_gv(), "dpi.proc.save");
        b_.CreateStore(proc_arg(), design_.dpi_caller_proc_gv());
    }
    if (design_.queries_->design_uses_home_arg()) {
        // LRM 24.3.1.
        saved.home = b_.CreateLoad(i8, design_.dpi_caller_home_gv(), "dpi.home.save");
        b_.CreateStore(callee_home(), design_.dpi_caller_home_gv());
    }
    // LRM 18.13. Exported tasks continue the caller thread's RNG; exported functions use the fallback state.
    saved.rng = b_.CreateLoad(raw_ptr_ty(), design_.dpi_caller_rng_gv(), "dpi.rng.save");
    b_.CreateStore(rng_slot_, design_.dpi_caller_rng_gv());
    return saved;
}

void BodyEmitter::dpi_restore_caller(const DpiCallerSave& saved) {
    b_.CreateStore(saved.in_task, design_.dpi_in_task_gv());
    if (saved.proc != nullptr) {
        b_.CreateStore(saved.proc, design_.dpi_caller_proc_gv());
    }
    if (saved.home != nullptr) {
        b_.CreateStore(saved.home, design_.dpi_caller_home_gv());
    }
    b_.CreateStore(saved.rng, design_.dpi_caller_rng_gv());
}

// LRM 35.
void BodyEmitter::lower_dpi_call(Index i, const CallInfo& ci, const Function& f, llvm::Value* scope) {
    if (ir_->region(ci.args).size() != f.param_types.size()) {
        internal_error(std::format("internal: DPI call to '{}' passes {} arguments for {} formals",
                                   f.name,
                                   ir_->region(ci.args).size(),
                                   f.param_types.size()));
    }
    llvm::Function*           cf = design_.sym(design_.fn_decls_[static_cast<uint32_t>(ci.func)]);
    std::vector<llvm::Value*> argv;
    struct DpiOut {
        Index        temp;
        DpiCType     ct;
        llvm::Value* scratch;
        llvm::Type*  cty;
        uint32_t     w;
    };
    std::vector<DpiOut>      outs;
    std::vector<OaWriteBack> oa_backs; // open-array out/inout actuals
    std::vector<llvm::Value*>  oa_heap;  // the C copies of open-array actuals, freed after the call
    size_t                     oa_count       = 0;
    bool                       has_scalar_out = false;
    for (size_t j = 0; j < f.dpi_arg_ctypes.size(); ++j) {
        const ArgDir d = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[j];
        if (f.dpi_arg_ctypes[j] == DpiCType::OpenArray) {
            ++oa_count;
        } else if (d != ArgDir::In) {
            has_scalar_out = true;
        }
    }
    const bool allow_zero_copy = !f.dpi_context && oa_count <= 1 && !has_scalar_out;
    size_t     k               = 0;
    for (Index a : ir_->region(ci.args)) {
        const DpiCType ct  = f.dpi_arg_ctypes[k];
        const ArgDir   dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        const uint32_t w   = width_of(f.param_types[k]);
        if (ct == DpiCType::String) {
            // Passed directly as NUL-terminated rt_string_data; valid only for the call duration.
            argv.push_back(b_.CreateCall(RUNTIME_FN(rt_string_data), { str_of(a) }));
        } else if (ct == DpiCType::OpenArray) {
            // LRM 35.5.6.2.
            argv.push_back(
              build_dpi_open_array_desc(a, f.dpi_arg_elem_ctypes[k], dir, allow_zero_copy, oa_backs, oa_heap));
        } else if (is_dpi_vec(ct)) {
            llvm::Value* scratch = dpi_vec_alloca(ct, dpi_nchunks(w));
            if (dir == ArgDir::In) {
                emit_encoding_check(value_of(a), type_of(a).four_state, i);
                dpi_vec_copyin(ct, value_of(a), type_of(a).four_state, w, scratch);
            } else if (dir == ArgDir::Inout) {
                const LValue alv = place(a, Access::Read).unguarded();
                const Plane in = lower_load(alv);
                emit_encoding_check(in, alv.four_state, i);
                dpi_vec_copyin(ct, in, alv.four_state, w, scratch);
            }
            argv.push_back(scratch);
            if (dir != ArgDir::In) {
                outs.push_back({ a, ct, scratch, nullptr, w });
            }
        } else if (dir == ArgDir::In) {
            emit_encoding_check(value_of(a), type_of(a).four_state, i);
            argv.push_back(dpi_arg_to_c(ct, value_of(a), type_of(a).four_state));
        } else {
            llvm::Type*  cty     = dpi_c_llvm_ty(ct);
            llvm::Value* scratch = entry_alloca(cty, "dpi.out");
            if (dir == ArgDir::Inout) {
                const LValue alv = place(a, Access::Read).unguarded();
                const Plane in = lower_load(alv);
                emit_encoding_check(in, alv.four_state, i);
                b_.CreateStore(dpi_arg_to_c(ct, in, alv.four_state), scratch);
            }
            argv.push_back(scratch);
            outs.push_back({ a, ct, scratch, cty, w });
        }
        ++k;
    }
    // LRM 35.8. Only import tasks publish caller identity.
    DpiCallerSave saved = f.is_dpi_task ? dpi_publish_caller() : DpiCallerSave{};
    // An imported function's C code can call an exported function, which needs the thread too.
    llvm::Value* outer_proc = nullptr;
    if (!f.is_dpi_task && design_.design_uses_process_ && !mod_.dpi_exports.empty()) {
        outer_proc = b_.CreateLoad(raw_ptr_ty(), design_.dpi_caller_proc_gv(), "dpi.proc.save");
        b_.CreateStore(proc_arg(), design_.dpi_caller_proc_gv());
    }
    // LRM 35.5.3.
    llvm::Value* scope_prev = f.dpi_context ? b_.CreateCall(RUNTIME_FN(rt_svdpi_scope_enter),
                                                            { scope != nullptr ? scope : dpi_scope_value(ci.func) })
                                            : nullptr;
    llvm::Value* r = b_.CreateCall(cf->getFunctionType(), cf, argv);
    if (scope_prev != nullptr) {
        b_.CreateCall(RUNTIME_FN(rt_svdpi_scope_leave), { scope_prev });
    }
    if (f.is_dpi_task) {
        dpi_restore_caller(saved);
    } else if (outer_proc != nullptr) {
        b_.CreateStore(outer_proc, design_.dpi_caller_proc_gv());
    }
    for (const DpiOut& o : outs) {
        const Plane pl = is_dpi_vec(o.ct)
                           ? dpi_vec_copyout(o.ct, o.scratch, o.w)
                           : dpi_c_to_plane(o.ct, b_.CreateLoad(o.cty, o.scratch));
        lower_store(place(o.temp, Access::Create).unguarded(), pl);
    }
    // LRM 35.6.2: each actual was written as if assigned its formal.
    for (const OaWriteBack& o : oa_backs) {
        if (o.marshal) {
            const OaMarshal& m = *o.marshal;
            if (m.queue_handle != nullptr) {
                b_.CreateCall(RUNTIME_FN(rt_dpi_oa_queue_unpack), { m.queue_handle, m.buf, b_.getInt32(m.ew / 8) });
            } else if (m.scalar) {
                const auto stride = static_cast<uint32_t>(layout_of(m.slot).extent().bytes);
                if (m.reverse) {
                    b_.CreateCall(RUNTIME_FN(rt_dpi_oa_reverse_copy),
                                  { o.data,
                                    b_.getInt32(stride),
                                    m.buf,
                                    b_.getInt32(m.ew / 8),
                                    b_.getInt32(m.n),
                                    b_.getInt32(m.ew / 8) });
                } else {
                    b_.CreateMemCpy(o.data,
                                    llvm::MaybeAlign(),
                                    m.buf,
                                    llvm::MaybeAlign(),
                                    b_.getInt64(static_cast<uint64_t>(m.n) * (m.ew / 8)));
                }
            } else {
                emit_dpi_oa_unpack_ir(m.buf, o.data, m.slot, m.n, m.ew, m.nch, m.has_z, m.is_logic, m.reverse);
            }
        }
        const CtxOverride ov(*this, o.actual.vif_ctx, design_.lvalue_ctx_anchor(o.actual));
        if (o.old) {
            llvm::Value* changed = b_.CreateICmpNE(
              b_.CreateCall(RUNTIME_FN(rt_dpi_oa_differs), { *o.old, o.data, o.bytes }), b_.getInt32(0));
            b_.CreateCall(RUNTIME_FN(rt_dpi_oa_free), { *o.old });
            auto* fn   = b_.GetInsertBlock()->getParent();
            auto* wake = llvm::BasicBlock::Create(ctx_, "dpi.oa.wake", fn);
            auto* cont = llvm::BasicBlock::Create(ctx_, "dpi.oa.cont", fn);
            b_.CreateCondBr(changed, wake, cont);
            b_.SetInsertPoint(wake);
            notify_container_mutation(o.actual);
            b_.CreateBr(cont);
            b_.SetInsertPoint(cont);
        }
        if (o.leaves != 0) {
            vcd_touch_lvalue(o.actual, o.leaves);
        }
    }
    for (llvm::Value* buf : oa_heap) {
        b_.CreateCall(RUNTIME_FN(rt_dpi_oa_free), { buf });
    }
    if (f.dpi_ret_ctype == DpiCType::String) {
        b_.CreateCall(RUNTIME_FN(rt_dpi_str_out),
                      { str_of(i), r, alloc_site_global(loc_text(i), "string") });
    } else if (f.dpi_ret_ctype != DpiCType::Void) {
        set_value(i, dpi_c_to_plane(f.dpi_ret_ctype, r));
    }
    // TODO: read the i32 disable acknowledgement from import tasks (LRM 35.9).
}

bool Emitter::design_uses_dpi() const {
    if (!mod_.dpi_exports.empty()) {
        return true;
    }
    for (size_t i = 0; i < mod_.function_count(); ++i) {
        if (mod_.function(static_cast<FunctionId>(i)).is_dpi) {
            return true;
        }
    }
    return false;
}

// LRM 35.5.3.
void DesignEmitter::build_dpi_scopes() {
    dpi_scope_names_.clear();
    dpi_scope_index_.clear();
    if (!design_uses_dpi()) {
        return;
    }
    const auto add = [&](const std::string& key, const std::string& name) {
        if (dpi_scope_index_.try_emplace(key, static_cast<uint32_t>(dpi_scope_names_.size())).second) {
            dpi_scope_names_.push_back(name);
        }
    };
    const auto add_of = [&](const Function& declaring, const std::string& text) {
        const std::string name = dpi_scope_name(declaring, text);
        add((subroutine_anchor(declaring) != SignalSlot::no_anchor ? "i:" : "g:") + name, name);
    };
    if (mod_.tops().empty()) {
        add("i:" + mod_.top_name, mod_.top_name);
    } else {
        for (const InstanceScope& top : mod_.tops()) {
            add("i:" + top.name, top.name);
        }
    }
    for (const DpiExport& ex : mod_.dpi_exports) {
        add_of(mod_.function(ex.func), ex.scope);
    }
    for (size_t i = 0; i < mod_.function_count(); ++i) {
        const Function& fn = mod_.function(static_cast<FunctionId>(i));
        if (fn.is_dpi && fn.dpi_context) {
            add_of(fn, fn.dpi_scope);
        }
    }
}

std::string DesignEmitter::dpi_scope_name(const Function& declaring, const std::string& text) const {
    const uint32_t a = subroutine_anchor(declaring);
    return a == SignalSlot::no_anchor ? text : tree_[a].path + text;
}

uint32_t DesignEmitter::dpi_scope_of(const Function& declaring, const std::string& text) const {
    const std::string name = dpi_scope_name(declaring, text);
    const auto        it   = dpi_scope_index_.find((subroutine_anchor(declaring) != SignalSlot::no_anchor ? "i:" : "g:") + name);
    if (it == dpi_scope_index_.end()) {
        internal_error("internal: DPI scope '" + name + "' is not registered");
    }
    return it->second;
}

llvm::Value* BodyEmitter::dpi_scope_value(FunctionId callee) {
    const auto [owner, ordinal] = design_.tree_.dpi_context_home(callee);
    const Function& fn          = mod_.function(callee);
    if (owner != SignalSlot::no_anchor) {
        if (owner == own_anchor_ && own_ctx_ != nullptr) {
            return ctx_field(owner, RecordPart::DpiScope, ordinal);
        }
        design_.taint("names the DPI scope of another instance");
    }
    return b_.getInt32(design_.dpi_scope_of(fn, fn.dpi_scope));
}

// LRM 35.5. Must run after emit_main creates @clotho.state.
void DesignEmitter::emit_dpi_exports() {
    // LRM 35.4.
    std::vector<std::vector<const DpiExport*>>              groups;
    ankerl::unordered_dense::map<std::string_view, size_t> by_name;
    for (const DpiExport& ex : mod_.dpi_exports) {
        const auto [it, fresh] = by_name.try_emplace(ex.extern_name, groups.size());
        if (fresh) {
            groups.emplace_back();
        }
        groups[it->second].push_back(&ex);
    }
    for (const auto& targets : groups) {
        BodyEmitter(*this).emit_dpi_export(targets);
    }
}

llvm::Type* Emitter::dpi_export_c_param_ty(DpiCType ct, ArgDir dir) {
    if (is_dpi_vec(ct) || ct == DpiCType::String || dir != ArgDir::In) {
        return raw_ptr_ty();
    }
    return dpi_c_llvm_ty(ct);
}

void BodyEmitter::emit_dpi_export_copyout(const std::vector<ExpOut>& outs, const std::vector<llvm::Value*>& str_temps) {
    for (const ExpOut& o : outs) {
        Plane pl = o.four ? Plane{ b_.CreateLoad(int_ty(2 * o.w), o.mm_ptr), b_.CreateLoad(int_ty(o.w), o.z_ptr) }
                          : two_val(b_.CreateLoad(int_ty(o.w), o.mm_ptr));
        if (is_dpi_vec(o.ct)) {
            dpi_vec_copyin(o.ct, pl, o.four, o.w, o.c_ptr); // plane -> C svVecVal
        } else {
            if (o.ct == DpiCType::Real || o.ct == DpiCType::Shortreal) {
                pl = real_plane(planes_to_real(pl, o.w));
            }
            b_.CreateStore(dpi_arg_to_c(o.ct, pl, o.four), o.c_ptr);
        }
    }
    for (llvm::Value* h : str_temps) {
        destroy_value(mod_.pool.string_type, h);
    }
}

// LRM 35.7, 35.8.
void BodyEmitter::emit_dpi_export(const std::vector<const DpiExport*>& targets) {
    const DpiExport& ex = *targets.front();
    const Function&  f  = mod_.function(ex.func);
    std::vector<llvm::Function*> svfns;
    for (const DpiExport* t : targets) {
        svfns.push_back(design_.sym(design_.fn_decls_[static_cast<uint32_t>(t->func)]));
        if (t->arg_ctypes != ex.arg_ctypes || t->arg_dirs != ex.arg_dirs || t->ret_ctype != ex.ret_ctype ||
            t->is_task != ex.is_task ||
            svfns.back()->getFunctionType() != svfns.front()->getFunctionType()) {
            internal_error("internal: the exports of c_identifier '" + ex.extern_name + "' differ in signature");
        }
    }

    std::vector<llvm::Type*> cparams;
    cparams.reserve(ex.arg_ctypes.size());
    for (size_t k = 0; k < ex.arg_ctypes.size(); ++k) {
        cparams.push_back(dpi_export_c_param_ty(ex.arg_ctypes[k], ex.arg_dirs[k]));
    }
    // LRM 35.8. Always returns 0 until disable protocol is wired.
    auto* cret  = ex.is_task ? b_.getInt32Ty() : dpi_c_llvm_ty(ex.ret_ctype);
    auto* fnty  = llvm::FunctionType::get(cret, cparams, false);
    auto* thunk = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage, ex.extern_name, env_->llmod);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", thunk));

    // LRM 35.8. Calling an exported task from an imported function (or outside an import task) is fatal.
    if (ex.is_task) {
        auto* legal_bb = llvm::BasicBlock::Create(ctx_, "dpi.task.legal", thunk);
        auto* bad_bb   = llvm::BasicBlock::Create(ctx_, "dpi.task.no_frame", thunk);
        b_.CreateCondBr(b_.CreateICmpNE(b_.CreateLoad(b_.getInt8Ty(), design_.dpi_in_task_gv(), "dpi.in_task"),
                                        b_.getInt8(0)),
                        legal_bb, bad_bb);
        b_.SetInsertPoint(bad_bb);
        b_.CreateCall(RUNTIME_FN(rt_dpi_export_task_no_task_frame), { b_.CreateGlobalString(ex.extern_name) });
        b_.CreateUnreachable();
        b_.SetInsertPoint(legal_bb);
    }

    std::vector<ExpOut>       outs;
    std::vector<llvm::Value*> str_temps; // input rt_string handles to deinit

    auto*                     ptr_ty = llvm::PointerType::getUnqual(ctx_);
    Caller                    caller{
        .rng     = design_.sym(design_.rng_global_), // LRM 18.13
        .process = llvm::ConstantPointerNull::get(ptr_ty),
        .home    = b_.getInt8(0), // LRM 24.3.1
    };
    // An export runs in the thread that called the import, null when none did (LRM 35.8, 9.7).
    if (design_.design_uses_process_) {
        caller.process = b_.CreateLoad(ptr_ty, design_.dpi_caller_proc_gv(), "dpi.proc");
    }
    if (ex.is_task) {
        caller.rng   = b_.CreateLoad(ptr_ty, design_.dpi_caller_rng_gv(), "dpi.rng");
        caller.wheel = design_.sym(design_.sched_state_.wheel_gv);
        if (design_.queries_->design_uses_home_arg()) {
            caller.home = b_.CreateLoad(b_.getInt8Ty(), design_.dpi_caller_home_gv(), "dpi.home");
        }
    }
    llvm::Value* resume = nullptr;
    if (ex.is_task) {
        resume = entry_alloca(ptr_ty, "dpi.task_record");
    }
    CallArgs call = begin_call(design_.signature(ex.func), caller, resume);
    for (size_t k = 0; k < ex.arg_ctypes.size(); ++k) {
        const DpiCType ct     = ex.arg_ctypes[k];
        const ArgDir   dir    = ex.arg_dirs[k];
        const uint32_t w      = width_of(f.param_types[k]);
        const bool     four   = abi_four_state(f.param_types[k]);
        llvm::Value*   cparam = thunk->getArg(k);
        const Formal&  formal = call.sig.formals[k];
        assert((ct == DpiCType::String || (formal.z != Formal::none) == four) &&
               "C can pass z to an exported subroutine (mark_never_z)");

        if (ct == DpiCType::String) { // input only (guarded)
            auto* h = entry_alloca(str_slot_ty(), "dpi.exp.str");
            blank_value(mod_.pool.string_type, h);
            b_.CreateCall(RUNTIME_FN(rt_dpi_str_out),
                          { h, cparam,
                            alloc_site_global(SourceText{ .where = "<unknown>" }, "string") });
            call.argv[formal.first] = h;
            str_temps.push_back(h);
        } else if (dir == ArgDir::In) {
            const Plane pl = is_dpi_vec(ct) ? dpi_vec_copyout(ct, cparam, w)
                                            : dpi_c_to_plane(ct, cparam);
            pass_value(call, formal, pl);
        } else {
            llvm::Value* mm_ptr = entry_alloca(int_ty(four ? 2 * w : w), "dpi.exp.mm");
            llvm::Value* z_ptr  = four ? entry_alloca(int_ty(w), "dpi.exp.z") : nullptr;
            if (dir == ArgDir::Inout) {
                Plane pl = is_dpi_vec(ct)
                             ? dpi_vec_copyout(ct, cparam, w)
                             : dpi_c_to_plane(ct, b_.CreateLoad(dpi_c_llvm_ty(ct), cparam));
                if (pl.fp != nullptr) {
                    pl = real_to_planes(fp_of(pl));
                }
                b_.CreateStore(pl.mm, mm_ptr);
                if (four) {
                    b_.CreateStore(pl.z, z_ptr);
                }
            }
            call.argv[formal.first] = mm_ptr;
            if (four) {
                call.argv[formal.z] = z_ptr;
            }
            outs.push_back({ cparam, mm_ptr, z_ptr, ct, w, four });
        }
    }

    const auto dispatch = [&]() -> llvm::Value* {
        const auto call_into = [&](size_t k) -> llvm::Value* {
            return emit_call(call, svfns[k], callee_record(targets[k]->func));
        };
        if (targets.size() == 1) {
            return call_into(0);
        }
        std::string exporters;
        for (const DpiExport* t : targets) {
            const Function& tf = mod_.function(t->func);
            if (!exporters.empty()) {
                exporters += ", ";
            }
            exporters += design_.dpi_scope_name(tf, t->scope);
            if (resolve_) {
                if (const SourceText where = resolve_(tf.span); where.where != "<unknown>") {
                    exporters += " (" + where.where + ")";
                }
            }
        }
        auto* none_bb = llvm::BasicBlock::Create(ctx_, "dpi.scope.none", thunk);
        auto* join_bb = llvm::BasicBlock::Create(ctx_, "dpi.scope.join", thunk);
        auto* sw = b_.CreateSwitch(b_.CreateCall(RUNTIME_FN(rt_svdpi_scope_index), {}, "dpi.scope"), none_bb, targets.size());
        std::vector<std::pair<llvm::Value*, llvm::BasicBlock*>> arms;
        ankerl::unordered_dense::set<uint32_t>                  seen;
        for (size_t k = 0; k < targets.size(); ++k) {
            const uint32_t index = design_.dpi_scope_of(mod_.function(targets[k]->func), targets[k]->scope);
            if (!seen.insert(index).second) {
                internal_error("internal: c_identifier '" + ex.extern_name + "' is exported twice from one scope");
            }
            auto* bb = llvm::BasicBlock::Create(ctx_, "dpi.scope." + std::to_string(k), thunk);
            sw->addCase(b_.getInt32(index), bb);
            b_.SetInsertPoint(bb);
            llvm::Value* v = call_into(k);
            b_.CreateBr(join_bb);
            arms.emplace_back(v, b_.GetInsertBlock());
        }
        b_.SetInsertPoint(none_bb);
        b_.CreateCall(RUNTIME_FN(rt_dpi_export_no_scope), { b_.CreateGlobalString(ex.extern_name), b_.CreateGlobalString(exporters) });
        b_.CreateUnreachable();
        b_.SetInsertPoint(join_bb);
        if (arms.front().first->getType()->isVoidTy()) {
            return arms.front().first;
        }
        auto* phi = b_.CreatePHI(arms.front().first->getType(), static_cast<unsigned>(arms.size()));
        for (const auto& [v, bb] : arms) {
            phi->addIncoming(v, bb);
        }
        return phi;
    };
    if (!ex.is_task) {
        llvm::Value* r = dispatch();
        emit_dpi_export_copyout(outs, str_temps);
        if (ex.ret_ctype == DpiCType::Void) {
            b_.CreateRetVoid();
            return;
        }
        b_.CreateRet(dpi_arg_to_c(ex.ret_ctype, call_result(call.sig, r), abi_four_state(f.return_type)));
        return;
    }

    b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), resume);
    llvm::Value* hdl  = dispatch();
    emit_trace_spawn(b_, hdl, RT_TRACE_ORG_EXPORT, "export \"DPI-C\" " + ex.extern_name, nullptr);
    emit_trace_dispatch(b_, hdl, RT_TRACE_INLINE);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
    llvm::Value* done = b_.CreateCall(coro_intr(llvm::Intrinsic::coro_done), { hdl });

    auto* done_bb = llvm::BasicBlock::Create(ctx_, "dpi.task.done", thunk);
    auto* susp_bb = llvm::BasicBlock::Create(ctx_, "dpi.task.suspended", thunk);
    b_.CreateCondBr(done, done_bb, susp_bb);

    // TODO: suspendable exported task (needs pooled worker stack). Refused loudly instead of returning half-run.
    b_.SetInsertPoint(susp_bb);
    b_.CreateCall(RUNTIME_FN(rt_dpi_export_task_suspended), { b_.CreateGlobalString(ex.extern_name) });
    b_.CreateUnreachable();

    b_.SetInsertPoint(done_bb);
    b_.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
    emit_dpi_export_copyout(outs, str_temps);
    // LRM 35.8. TODO: return 1 when the task was terminated by disable.
    b_.CreateRet(b_.getInt32(0));
}

// LRM 35.5.6.
llvm::Value* BodyEmitter::dpi_arg_to_c(DpiCType t, Plane p, bool four) {
    switch (t) {
        case DpiCType::Byte:
            return cast(must_of(p, four), 8, true);
        case DpiCType::Shortint:
            return cast(must_of(p, four), 16, true);
        case DpiCType::Int:
            return cast(must_of(p, four), 32, true);
        case DpiCType::Longint:
            return cast(must_of(p, four), 64, true);
        case DpiCType::Real:
        case DpiCType::Shortreal:
            return fp_of(p);
        case DpiCType::Chandle:
            return b_.CreateIntToPtr(cast(must_of(p, four), 64, false), raw_ptr_ty());
        case DpiCType::BitScalar:
            return cast(must_of(p, four), 8, false); // zext the 1-bit value to svBit
        case DpiCType::LogicScalar: {
            // Materialize z safely because a 4-state Plane may have no z plane.
            const uint32_t w    = width_of(p, four);
            llvm::Value*   zbit = (!four || p.z == nullptr) ? b_.getFalse()
                                                            : b_.CreateICmpNE(p.z, zero(w));
            return b_.CreateSelect(
              zbit, b_.getInt8(2),
              b_.CreateSelect(b_.CreateICmpNE(must_of(p, four), zero(w)), b_.getInt8(1),
                              b_.CreateSelect(b_.CreateICmpNE(may_of(p, four), zero(w)),
                                              b_.getInt8(3), b_.getInt8(0))));
        }
        default:
            internal_error("internal: DPI void argument");
    }
}

Plane BodyEmitter::dpi_c_to_plane(DpiCType t, llvm::Value* r) {
    switch (t) {
        case DpiCType::Byte:
        case DpiCType::Shortint:
        case DpiCType::Int:
        case DpiCType::Longint:
            return two_val(r); // the C iW is the 2-state value plane
        case DpiCType::Real:
        case DpiCType::Shortreal:
            return real_plane(r);
        case DpiCType::Chandle:
            return two_val(b_.CreatePtrToInt(r, int_ty(64)));
        case DpiCType::BitScalar:
            return two_val(b_.CreateTrunc(r, int_ty(1)));
        case DpiCType::LogicScalar: {
            llvm::Value* must = b_.CreateICmpEQ(r, b_.getInt8(1));
            llvm::Value* may  = b_.CreateICmpNE(r, b_.getInt8(0));
            llvm::Value* z    = b_.CreateICmpEQ(r, b_.getInt8(2));
            return packed(must, may, z);
        }
        default:
            internal_error("internal: DPI void return has no value");
    }
}

// The native LLVM type of a DPI-C scalar (LRM 35.5.6): the by-value C type
// each SV scalar maps to. Wider SV types never reach here (frontend-guarded).
llvm::Type* Emitter::dpi_c_llvm_ty(DpiCType t) {
    switch (t) {
        case DpiCType::Void:
            return b_.getVoidTy();
        case DpiCType::Byte:
        case DpiCType::BitScalar:   // svBit
        case DpiCType::LogicScalar: // svLogic
            return b_.getInt8Ty();
        case DpiCType::Shortint:
            return b_.getInt16Ty();
        case DpiCType::Int:
            return b_.getInt32Ty();
        case DpiCType::Longint:
            return b_.getInt64Ty();
        case DpiCType::Real:
            return b_.getDoubleTy();
        case DpiCType::Shortreal:
            return b_.getFloatTy();
        case DpiCType::Chandle:
            return raw_ptr_ty(); // void*
        case DpiCType::String:
            return raw_ptr_ty(); // char* (input const char* by value; return char*)
        case DpiCType::BitVec:
        case DpiCType::LogicVec:
        case DpiCType::OpenArray:
            internal_error("internal: DPI vec / open array has no by-value C type");
    }
    internal_error("internal: unknown DPI C type");
}

bool Emitter::is_dpi_vec(DpiCType ct) {
    return ct == DpiCType::BitVec || ct == DpiCType::LogicVec;
}

// Declare a DPI-C import (LRM 35) as an external C function. A `pure` import
// is marked readnone + willreturn + nounwind.
llvm::Function* Emitter::declare_dpi_import(FunctionId id) {
    const Function&          f   = mod_.function(id);
    auto*                    ptr = llvm::PointerType::getUnqual(ctx_);
    std::vector<llvm::Type*> params;
    params.reserve(f.dpi_arg_ctypes.size());
    for (size_t k = 0; k < f.dpi_arg_ctypes.size(); ++k) {
        const ArgDir   dir = f.arg_dirs.empty() ? ArgDir::In : f.arg_dirs[k];
        const DpiCType ct  = f.dpi_arg_ctypes[k];
        const bool by_ptr = is_dpi_vec(ct) || ct == DpiCType::OpenArray || dir != ArgDir::In;
        params.push_back(by_ptr ? ptr : dpi_c_llvm_ty(ct));
    }
    // An import task returns `int` even though the SV task has no return value
    // (LRM 35.8). The SV side ignores it; reading it is the disable protocol (LRM 35.9).
    llvm::Type* rty  = f.is_dpi_task ? b_.getInt32Ty() : dpi_c_llvm_ty(f.dpi_ret_ctype);
    auto* fnty   = llvm::FunctionType::get(rty, params, false);
    auto  callee = env_->llmod.getOrInsertFunction(f.extern_name, fnty);
    auto* fn     = llvm::dyn_cast<llvm::Function>(callee.getCallee());
    if (fn == nullptr) {
        // A C identifier (LRM 35.5.4) has no '.', which every other symbol declared by now has.
        internal_error("internal: DPI import '" + f.extern_name + "' takes the name of a variable of the design",
                       f.span);
    }
    if (f.is_pure) {
        fn->setDoesNotAccessMemory();
        fn->setWillReturn();
        fn->setDoesNotThrow();
    }
    return fn;
}

} // namespace clotho::ir::backend
