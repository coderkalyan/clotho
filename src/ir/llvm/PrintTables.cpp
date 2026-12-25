// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// `%p`: the constant tables the runtime prints a value from (rt_print_type in
// runtime/Runtime.h), each the join of a PrintKind byte string, which says what the source
// type is, and the IR type, which says where the parts of a value are stored.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// Reads a PrintKind byte string front to back.
class PrintDescReader {
public:
    explicit PrintDescReader(std::string_view desc)
      : rest_(desc) {}

    uint8_t u8() {
        return static_cast<uint8_t>(bytes(1)[0]);
    }
    uint32_t u32() {
        uint32_t v = 0;
        for (uint32_t i = 0; i < 4; ++i) {
            v |= uint32_t{ u8() } << (8 * i);
        }
        return v;
    }
    std::string_view name() {
        return bytes(u32());
    }
    std::string_view bytes(size_t n) {
        const std::string_view out = rest_.substr(0, n);
        rest_.remove_prefix(n);
        return out;
    }

private:
    std::string_view rest_;
};

namespace {

// The fields of an rt_print_type that are not null or zero for every kind.
struct PrintType {
    uint32_t        kind        = 0;
    uint32_t        width       = 0;
    bool            is_signed   = false;
    bool            four_state  = false;
    uint32_t        z_off       = 0;
    uint32_t        tag_bits    = 0;
    uint64_t        count       = 0;
    uint64_t        stride      = 0;
    llvm::Constant* members     = nullptr;
    llvm::Constant* elem        = nullptr;
    llvm::Constant* key         = nullptr;
    llvm::Constant* key_table   = nullptr;
    llvm::Constant* key_ops     = nullptr;
    bool            key_signed  = false;
    llvm::Constant* handle_name = nullptr;
};

} // namespace

llvm::Constant* DesignEmitter::print_constant(llvm::Constant* value, const char* name) {
    auto* gv = new llvm::GlobalVariable(env_->llmod,
                                        value->getType(),
                                        /*isConstant=*/true,
                                        llvm::GlobalValue::PrivateLinkage,
                                        value,
                                        name);
    return gv;
}

// The node at the front of `desc`. `type` is where the value is stored, Ref::Invalid for one
// that is a part of a packed value, whose width its parent gives as `width`. `count` is the
// length of an array slice, whose `type` is that of the whole array.
llvm::Constant* DesignEmitter::print_node(PrintDescReader&        desc,
                                          Ref                     type,
                                          uint32_t                width,
                                          std::optional<uint64_t> count) {
    const auto null_or = [&](llvm::Constant* c) {
        return c != nullptr ? c : llvm::ConstantPointerNull::get(raw_ptr_ty());
    };
    const auto name_of = [&](std::string_view name) -> llvm::Constant* {
        return print_constant(llvm::ConstantDataArray::getString(ctx_, name), "clotho.print.name");
    };
    const auto member = [&](llvm::Constant* name, uint64_t at, llvm::Constant* node, llvm::Constant* value) {
        return llvm::ConstantStruct::getAnon(ctx_, { name, b_.getInt64(at), null_or(node), null_or(value) });
    };
    PrintType  out;
    const auto members_of = [&](const std::vector<llvm::Constant*>& rows) {
        out.count = rows.size();
        if (!rows.empty()) {
            auto* ty    = llvm::ArrayType::get(rows.front()->getType(), rows.size());
            out.members = print_constant(llvm::ConstantArray::get(ty, rows), "clotho.print.members");
        }
    };
    // Of a packed or real value: its width, and the layout of its own slot.
    const auto leaf = [&] {
        if (type == Ref::Invalid) {
            out.width = width;
            return;
        }
        const Layout lay    = mod_.pool.layout(type);
        const auto   planes = storage_.planes(type);
        out.width           = lay.width == 0 ? 1 : lay.width;
        out.four_state      = lay.domain == Domain::Four;
        out.z_off           = planes.size() > 1 ? static_cast<uint32_t>(planes.offset(1)) : 0;
    };

    switch (static_cast<PrintKind>(desc.u8())) {
        case PrintKind::Integral:
            out.kind      = rt_print_integral;
            out.is_signed = desc.u8() != 0;
            leaf();
            break;
        case PrintKind::Real:
            out.kind = rt_print_real;
            leaf();
            break;
        case PrintKind::String:
            out.kind = rt_print_string;
            break;
        case PrintKind::Handle:
            out.kind        = rt_print_handle;
            out.handle_name = name_of(desc.name());
            break;
        case PrintKind::Enum: {
            out.kind      = rt_print_enum;
            out.is_signed = desc.u8() != 0;
            leaf();
            std::vector<llvm::Constant*> rows;
            for (uint32_t n = desc.u32(); n != 0; --n) {
                const std::string_view value = desc.bytes(3 * ((out.width + 7) / 8));
                llvm::Constant* const  image = print_constant(
                  llvm::ConstantDataArray::getString(ctx_, value, /*AddNull=*/false), "clotho.print.value");
                rows.push_back(member(name_of(desc.name()), 0, nullptr, image));
            }
            members_of(rows);
            break;
        }
        case PrintKind::PackedStruct: {
            out.kind = rt_print_packed_struct;
            leaf();
            std::vector<llvm::Constant*> rows;
            for (uint32_t n = desc.u32(); n != 0; --n) {
                llvm::Constant* const name = name_of(desc.name());
                const uint32_t        lsb  = desc.u32();
                const uint32_t        bits = desc.u32();
                llvm::Constant* const node = print_node(desc, Ref::Invalid, bits, std::nullopt);
                rows.push_back(member(name, lsb, node, nullptr));
            }
            members_of(rows);
            break;
        }
        case PrintKind::Tagged: {
            out.kind = rt_print_tagged;
            leaf();
            out.tag_bits = desc.u32();
            std::vector<llvm::Constant*> rows;
            for (uint32_t n = desc.u32(); n != 0; --n) {
                llvm::Constant* const name = name_of(desc.name());
                const uint32_t        bits = desc.u32();
                llvm::Constant* const node = bits != 0 ? print_node(desc, Ref::Invalid, bits, std::nullopt) : nullptr;
                rows.push_back(member(name, 0, node, nullptr));
            }
            members_of(rows);
            break;
        }
        case PrintKind::Struct: {
            out.kind                   = rt_print_struct;
            const MemberLayout& layout = storage_.members(type);
            const uint32_t      n      = desc.u32();
            assert(n == layout.size() && "a description of every member");
            std::vector<llvm::Constant*> rows;
            for (uint32_t k = 0; k < n; ++k) {
                llvm::Constant* const name = name_of(desc.name());
                llvm::Constant* const node = print_node(desc, layout[k].type, 0, std::nullopt);
                rows.push_back(member(name, layout.offset(k), node, nullptr));
            }
            members_of(rows);
            break;
        }
        case PrintKind::List: {
            const Type& t = std::get<Type>(mod_.pool.get(type));
            out.kind      = t.kind == Type::Kind::Queue      ? rt_print_queue
                            : t.kind == Type::Kind::DynArray ? rt_print_dynarr
                                                             : rt_print_array;
            if (t.kind == Type::Kind::UnpackedArray) {
                out.count = count.value_or(array_dim(t));
            }
            out.stride = storage_.extent(t.element).bytes;
            out.elem   = print_node(desc, t.element, 0, std::nullopt);
            break;
        }
        case PrintKind::Assoc: {
            const AssocKeyInfo key = assoc_key_info(type);
            out.kind               = rt_print_assoc;
            // A wildcard index has no key type: its keys are 64-bit unsigned.
            out.key        = print_node(desc, key.wildcard ? Ref::Invalid : key.key_ty, 64, std::nullopt);
            out.key_signed = key.is_signed;
            if (key.is_agg) {
                out.key_table = key_table(key.key_ty);
                out.key_ops   = elem_ops_for(key.key_ty);
            }
            out.elem = print_node(desc, std::get<Type>(mod_.pool.get(type)).element, 0, std::nullopt);
            break;
        }
    }
    return print_constant(llvm::ConstantStruct::getAnon(ctx_,
                                                        { b_.getInt32(out.kind),
                                                          b_.getInt32(out.width),
                                                          b_.getInt32(out.is_signed ? 1 : 0),
                                                          b_.getInt32(out.four_state ? 1 : 0),
                                                          b_.getInt32(out.z_off),
                                                          b_.getInt32(out.tag_bits),
                                                          b_.getInt64(out.count),
                                                          b_.getInt64(out.stride),
                                                          null_or(out.members),
                                                          null_or(out.elem),
                                                          null_or(out.key),
                                                          null_or(out.key_table),
                                                          null_or(out.key_ops),
                                                          b_.getInt32(out.key_signed ? 1 : 0),
                                                          null_or(out.handle_name) }),
                          "clotho.print.type");
}

llvm::Constant* DesignEmitter::print_type(const std::string& desc, Ref type, std::optional<uint64_t> count) {
    auto [it, inserted] = env_->print_types.try_emplace({ desc, type, count.value_or(0) });
    if (inserted) {
        PrintDescReader reader(desc);
        it->second = print_node(reader, type, 0, count);
    }
    return it->second;
}

void BodyEmitter::lower_format_p(Index i) {
    const auto&       p     = ir_->payload(i).op_extra;
    const auto        info  = ir_->extra_data<FormatPInfo>(p.extra);
    const std::string desc  = ir_->extra_bytes(info.desc, info.desc_len);
    llvm::Value*      value = nullptr;
    llvm::Constant*   type  = nullptr;
    if (is_handle_type(info.type)) {
        const Guarded box = place(p.op, Access::Read);
        value             = lv_handle_ptr(box, HandleUse::Read);
        type              = design_.print_type(desc, box.type, std::nullopt);
    } else if (is_agg_abi(info.type)) {
        const Guarded           g = place(p.op, Access::Read);
        const Type&             t = std::get<Type>(mod_.pool.get(info.type));
        std::optional<uint64_t> count;
        if (t.kind == Type::Kind::UnpackedArray) {
            count = array_dim(t);
        }
        value = agg_read_ptr(g, g.type);
        type  = design_.print_type(desc, g.type, count);
    } else {
        if (std::get<Type>(mod_.pool.get(info.type)).kind == Type::Kind::String) {
            value = str_of(p.op);
        } else {
            const DynElem e = design_.elem_desc(info.type);
            value           = entry_alloca(e.slot_ty, "print.value");
            lower_store(elem_scratch_lvalue(value, e), value_of(p.op));
        }
        type = design_.print_type(desc, info.type, std::nullopt);
    }
    b_.CreateCall(RUNTIME_FN(rt_format_p),
                  { str_of(i), value, type, b_.getInt32(info.exact), alloc_site_global(loc_text(i), "string") });
}

} // namespace clotho::ir::backend
