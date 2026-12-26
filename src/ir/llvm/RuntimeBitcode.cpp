
#include "ir/llvm/RuntimeBitcode.h"
#include "ir/llvm/RuntimeTypes.h"

#include "ir/llvm/LlvmBuilder.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <compare>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/StringSet.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/Instructions.h>
#include <llvm/Linker/Linker.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Transforms/IPO/Internalize.h>
#include <llvm/Transforms/Utils/Cloning.h>

namespace clotho::ir {

namespace {

constexpr std::array<std::string_view, 4> kInlined = { "rt_queue_push_back",
                                                       "rt_queue_push_front",
                                                       "rt_queue_pop_back",
                                                       "rt_queue_pop_front" };

struct Specialized {
    std::string_view name;
    unsigned         descriptor_param;
};
constexpr std::array<Specialized, 2> kSpecialized = {
    Specialized{ "rt_queue_insert", 1 },
    Specialized{ "rt_queue_delete_idx", 1 },
};

// The calls that encode a key by a table, with the table's parameter.
constexpr std::array<Specialized, 5> kKeyCalls = {
    Specialized{ "rt_assoc_get_raw", 2 },    Specialized{ "rt_assoc_put_raw", 3 },
    Specialized{ "rt_assoc_exists_raw", 2 }, Specialized{ "rt_assoc_delete_raw", 3 },
    Specialized{ "rt_assoc_step_raw", 2 },
};
constexpr std::string_view kKeyEncoder = "rt_key_encode";

bool is_engine_entry(std::string_view name) {
    return name == kKeyEncoder || std::ranges::find(kInlined, name) != kInlined.end() ||
           std::ranges::any_of(kSpecialized, [&](const Specialized& s) { return s.name == name; });
}

std::string engine_copy_name(std::string_view name) {
    return std::string(name) + ".engine";
}

std::vector<llvm::CallBase*> repeated_calls(llvm::Function& f) {
    std::vector<llvm::CallBase*> calls;
    for (llvm::User* user : f.users()) {
        if (auto* call = llvm::dyn_cast<llvm::CallBase>(user);
            call != nullptr && call->getCalledFunction() == &f && !call->hasFnAttr(llvm::Attribute::Cold)) {
            calls.push_back(call);
        }
    }
    return calls;
}

// The key tables of the calls that may run more than once, less those whose encoder a copy
// would not make faster: one of nested fields alone, which the runtime encodes either way.
std::vector<llvm::GlobalVariable*> repeated_key_tables(llvm::Module& m) {
    std::vector<llvm::GlobalVariable*> tables;
    for (const Specialized& s : kKeyCalls) {
        llvm::Function* f = m.getFunction(s.name);
        if (f == nullptr) {
            continue;
        }
        for (llvm::CallBase* call : repeated_calls(*f)) {
            auto* table = llvm::cast<llvm::GlobalVariable>(call->getArgOperand(s.descriptor_param));
            if (std::ranges::find(tables, table) != tables.end()) {
                continue;
            }
            const auto* rows = llvm::cast<llvm::GlobalVariable>(
              table->getInitializer()->getOperand(backend::rt_types::field_index<&rt_key_table::fields>));
            for (const llvm::Use& row : rows->getInitializer()->operands()) {
                const auto* kind = llvm::cast<llvm::ConstantInt>(llvm::cast<llvm::Constant>(row)->getAggregateElement(
                  backend::rt_types::field_index<&rt_key_field::kind>));
                if (kind->getZExtValue() <= rt_key_field_string) {
                    tables.push_back(table);
                    break;
                }
            }
        }
    }
    return tables;
}

// The functions that copy and destroy one element, and the field of a descriptor that names the
// copy made for its type.
struct ElementFunction {
    const char* name;
    unsigned    field;
};
constexpr std::array<ElementFunction, 2> kElementFunctions = {
    ElementFunction{ "rt_elem_copy", backend::rt_types::field_index<&rt_elem_ops::copy> },
    ElementFunction{ "rt_elem_destroy", backend::rt_types::field_index<&rt_elem_ops::destroy> },
};

// The most parts an element has for a copy of the element functions to be made for it. More
// make a loop that reads the table of parts, which the function for any descriptor does too.
constexpr uint64_t kPartsUnrolled = 16;

uint64_t number_field(const llvm::GlobalVariable& ops, unsigned field) {
    return llvm::cast<llvm::ConstantInt>(ops.getInitializer()->getAggregateElement(field))->getZExtValue();
}

bool gets_element_copies(const llvm::GlobalVariable& ops) {
    return number_field(ops, backend::rt_types::field_index<&rt_elem_ops::nleaves>) <= kPartsUnrolled;
}

// The descriptors of the struct elements that the runtime may copy or destroy more than once:
// those a repeated call is given, and those inside them. An element of one part is left out,
// where the runtime does as well without a copy.
std::vector<llvm::GlobalVariable*> repeated_struct_descriptors(llvm::Module& m) {
    std::vector<llvm::GlobalVariable*>           reached;
    llvm::SmallPtrSet<llvm::GlobalVariable*, 16> seen;
    const auto                                   reach = [&](llvm::Constant* c) {
        auto* const ops = llvm::dyn_cast<llvm::GlobalVariable>(c);
        if (ops != nullptr && seen.insert(ops).second) {
            reached.push_back(ops);
        }
    };
    for (llvm::GlobalVariable& gv : m.globals()) {
        const auto* type = llvm::dyn_cast<llvm::StructType>(gv.getValueType());
        if (type != nullptr && type->hasName() && type->getName().starts_with(kElemOpsTypeName) &&
            gv.hasInitializer() && std::ranges::any_of(gv.users(), [](const llvm::User* user) {
                const auto* call = llvm::dyn_cast<llvm::CallBase>(user);
                return call != nullptr && !call->hasFnAttr(llvm::Attribute::Cold);
            })) {
            reach(&gv);
        }
    }
    for (size_t i = 0; i < reached.size(); ++i) {
        const llvm::Constant* const init = reached[i]->getInitializer();
        reach(init->getAggregateElement(backend::rt_types::field_index<&rt_elem_ops::inner>));
        if (const auto* leaves = llvm::dyn_cast<llvm::GlobalVariable>(
              init->getAggregateElement(backend::rt_types::field_index<&rt_elem_ops::leaves>))) {
            for (const llvm::Use& leaf : leaves->getInitializer()->operands()) {
                reach(llvm::cast<llvm::Constant>(leaf)->getAggregateElement(
                  backend::rt_types::field_index<&rt_elem_leaf::ops>));
            }
        }
    }
    std::erase_if(reached, [](const llvm::GlobalVariable* ops) {
        return number_field(*ops, backend::rt_types::field_index<&rt_elem_ops::kind>) != rt_elem_aggregate ||
               !gets_element_copies(*ops);
    });
    return reached;
}

bool has_repeated_engine_call(llvm::Module& m) {
    for (llvm::Function& f : m) {
        if (f.isDeclaration() && is_engine_entry(f.getName()) && !repeated_calls(f).empty()) {
            return true;
        }
    }
    return false;
}

// Strip target-cpu/features/tune attributes so the inliner does not reject the bitcode.
void strip_build_attributes(llvm::Function& f) {
    std::vector<std::string> names;
    for (const llvm::Attribute a : f.getAttributes().getFnAttrs()) {
        if (a.isStringAttribute()) {
            names.push_back(a.getKindAsString().str());
        }
    }
    for (const std::string& name : names) {
        f.removeFnAttr(name);
    }
    for (const llvm::Attribute::AttrKind kind : { llvm::Attribute::UWTable,
                                                  llvm::Attribute::StackProtect,
                                                  llvm::Attribute::StackProtectStrong,
                                                  llvm::Attribute::StackProtectReq,
                                                  llvm::Attribute::NoCfCheck }) {
        f.removeFnAttr(kind);
    }
}

bool route_repeated_calls(llvm::Module& m, llvm::Module& src) {
    for (llvm::Function& f : src) {
        if (!f.isDeclaration() && is_engine_entry(f.getName())) {
            f.setName(engine_copy_name(f.getName()));
        }
    }
    std::vector<llvm::Function*> entries;
    for (llvm::Function& f : m) {
        if (f.isDeclaration() && is_engine_entry(f.getName())) {
            entries.push_back(&f);
        }
    }
    bool routed = false;
    for (llvm::Function* runtime : entries) {
        const std::string name = engine_copy_name(runtime->getName());
        const std::vector<llvm::CallBase*> calls = repeated_calls(*runtime);
        if (calls.empty() || src.getFunction(name) == nullptr) {
            continue;
        }
        auto* copy = llvm::Function::Create(runtime->getFunctionType(), llvm::GlobalValue::ExternalLinkage, name, &m);
        for (llvm::CallBase* call : calls) {
            call->setCalledFunction(copy);
        }
        if (runtime->use_empty()) {
            runtime->eraseFromParent();
        }
        routed = true;
    }
    return routed;
}

// With `keep_param`, the copy has the type of the generic function and ignores the descriptor
// it is passed.
llvm::Function* clone_for_descriptor(llvm::Function&           generic,
                                     unsigned                  descriptor_param,
                                     llvm::GlobalVariable*     ops,
                                     llvm::Attribute::AttrKind inlining,
                                     bool                      keep_param = false) {
    const llvm::FunctionType* generic_ty = generic.getFunctionType();
    assert(descriptor_param < generic_ty->getNumParams() && "the descriptor is a parameter");
    assert(generic_ty->getParamType(descriptor_param)->isPointerTy() && "the descriptor is passed by pointer");
    std::vector<llvm::Type*> params;
    for (unsigned i = 0; i < generic_ty->getNumParams(); ++i) {
        if (keep_param || i != descriptor_param) {
            params.push_back(generic_ty->getParamType(i));
        }
    }
    auto* clone = llvm::Function::Create(llvm::FunctionType::get(generic_ty->getReturnType(), params, false),
                                         llvm::GlobalValue::InternalLinkage,
                                         generic.getName() + "." + ops->getName(),
                                         generic.getParent());
    llvm::ValueToValueMapTy vmap;
    unsigned                next = 0;
    for (llvm::Argument& arg : generic.args()) {
        const bool descriptor = arg.getArgNo() == descriptor_param;
        vmap[&arg]            = descriptor ? static_cast<llvm::Value*>(ops) : clone->getArg(next);
        next += keep_param || !descriptor ? 1 : 0;
    }
    llvm::SmallVector<llvm::ReturnInst*, 4> returns;
    llvm::ClonedCodeInfo                    info;
    llvm::CloneAndPruneFunctionInto(clone, &generic, vmap, /*ModuleLevelChanges=*/false, returns, "", info);
    if (inlining != llvm::Attribute::None) {
        clone->addFnAttr(inlining);
    }
    return clone;
}

// Plain-bytes descriptors (rt_elem_pod) share copies by stride.
struct CopyKey {
    const llvm::GlobalVariable* descriptor = nullptr; // null for plain bytes
    uint64_t                    stride     = 0;       // 0 otherwise

    auto operator<=>(const CopyKey&) const = default;
};

CopyKey copy_key(const llvm::GlobalVariable* ops) {
    if (!ops->hasInitializer()) {
        return { ops, 0 };
    }
    const auto* init = llvm::cast<llvm::ConstantStruct>(ops->getInitializer());
    const uint64_t kind =
      llvm::cast<llvm::ConstantInt>(init->getOperand(backend::rt_types::field_index<&rt_elem_ops::kind>))
        ->getZExtValue();
    if (kind != rt_elem_pod) {
        return { ops, 0 };
    }
    return { nullptr,
             llvm::cast<llvm::ConstantInt>(init->getOperand(backend::rt_types::field_index<&rt_elem_ops::stride>))
               ->getZExtValue() };
}

std::map<CopyKey, llvm::Function*> specialize_on_descriptor(
  llvm::Function&           generic,
  unsigned                  descriptor_param,
  llvm::Attribute::AttrKind inlining,
  bool (*wanted)(const llvm::GlobalVariable& ops) = [](const llvm::GlobalVariable& /*ops*/) { return true; }) {
    std::vector<llvm::CallBase*> sites;
    for (llvm::User* user : generic.users()) {
        if (auto* call = llvm::dyn_cast<llvm::CallBase>(user);
            call != nullptr && call->getCalledFunction() == &generic) {
            sites.push_back(call);
        }
    }
    std::map<CopyKey, llvm::Function*> clones;
    for (llvm::CallBase* call : sites) {
        auto* ops = llvm::dyn_cast<llvm::GlobalVariable>(call->getArgOperand(descriptor_param));
        if (ops == nullptr || !wanted(*ops)) {
            continue;
        }
        llvm::Function*& clone = clones[copy_key(ops)];
        if (clone == nullptr) {
            clone = clone_for_descriptor(generic, descriptor_param, ops, inlining);
        }
        std::vector<llvm::Value*> args;
        for (unsigned i = 0; i < call->arg_size(); ++i) {
            if (i != descriptor_param) {
                args.push_back(call->getArgOperand(i));
            }
        }
        backend::LlvmBuilder at(call);
        at.CreateCall(clone->getFunctionType(), clone, args);
        call->eraseFromParent();
    }
    return clones;
}

void erase_unused(llvm::Function& f) {
    if (f.use_empty()) {
        f.eraseFromParent();
    }
}

// Folds the descriptor a function was copied for. A loop over the descriptor's rows is unrolled
// while its body is still one call, and inlining each call then copies only what its row
// needs. The baseline pipeline has no loop passes, so none of this waits for the design's own.
class DescriptorFolder {
public:
    void run(llvm::Function& f) {
        if (!passes_) {
            passes_.emplace();
        }
        llvm::FunctionAnalysisManager& fam = passes_->fam;
        passes_->unroll.run(f, fam);
        std::vector<llvm::CallBase*> rows;
        for (llvm::BasicBlock& block : f) {
            for (llvm::Instruction& inst : block) {
                auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
                if (call != nullptr && call->getCalledFunction() != nullptr &&
                    !call->getCalledFunction()->isDeclaration()) {
                    rows.push_back(call);
                }
            }
        }
        for (llvm::CallBase* call : rows) {
            llvm::InlineFunctionInfo info;
            const auto               result = llvm::InlineFunction(*call, info);
            assert(result.isSuccess() && "what handles a row can be inlined");
            (void)result;
        }
        fam.invalidate(f, llvm::PreservedAnalyses::none());
        passes_->fold.run(f, fam);
        fam.clear(f, f.getName());
    }

private:
    // Set up on first use: most modules that link the bitcode have nothing to fold.
    struct Passes {
        Passes() {
            pb.registerModuleAnalyses(mam);
            pb.registerCGSCCAnalyses(cgam);
            pb.registerFunctionAnalyses(fam);
            pb.registerLoopAnalyses(lam);
            pb.crossRegisterProxies(lam, fam, cgam, mam);
            llvm::cantFail(pb.parsePassPipeline(unroll, "loop(loop-unroll-full)"));
            llvm::cantFail(pb.parsePassPipeline(fold,
                                                "sroa,loop(loop-unroll-full),early-cse<memssa>,"
                                                "instcombine<no-verify-fixpoint>,simplifycfg"));
        }

        llvm::PassBuilder             pb;
        llvm::LoopAnalysisManager     lam;
        llvm::FunctionAnalysisManager fam;
        llvm::CGSCCAnalysisManager    cgam;
        llvm::ModuleAnalysisManager   mam;
        llvm::FunctionPassManager     unroll;
        llvm::FunctionPassManager     fold;
    };
    std::optional<Passes> passes_;
};

void specialize_key_encoders(llvm::Module&                             m,
                             const std::vector<llvm::GlobalVariable*>& tables,
                             DescriptorFolder&                         folder) {
    llvm::Function* generic = m.getFunction(engine_copy_name(kKeyEncoder));
    if (generic == nullptr) {
        assert(tables.empty() && "the encoder is linked for the tables that want a copy");
        return;
    }
    for (llvm::GlobalVariable* table : tables) {
        auto*                        init = llvm::cast<llvm::ConstantStruct>(table->getInitializer());
        std::vector<llvm::Constant*> fields;
        for (const llvm::Use& field : init->operands()) {
            fields.push_back(llvm::cast<llvm::Constant>(field));
        }
        llvm::Function* const encoder =
          clone_for_descriptor(*generic, 0, table, llvm::Attribute::NoInline, /*keep_param=*/true);
        encoder->setAttributes(generic->getAttributes());
        folder.run(*encoder);
        fields[backend::rt_types::field_index<&rt_key_table::encode>] = encoder;
        table->setInitializer(llvm::ConstantStruct::get(init->getType(), fields));
    }
    generic->eraseFromParent();
}

void apply_inlining_policy(llvm::Module& m) {
    for (const std::string_view name : kInlined) {
        if (llvm::Function* f = m.getFunction(engine_copy_name(name)); f != nullptr && !f->isDeclaration()) {
            specialize_on_descriptor(*f, 1, llvm::Attribute::AlwaysInline);
            erase_unused(*f);
        }
    }
    for (const Specialized& s : kSpecialized) {
        if (llvm::Function* f = m.getFunction(engine_copy_name(s.name)); f != nullptr && !f->isDeclaration()) {
            // One copy, shared by every call.
            specialize_on_descriptor(*f, s.descriptor_param, llvm::Attribute::NoInline);
            erase_unused(*f);
        }
    }
}

// Copy the element functions for the types that the engine's functions call them with, and for
// each of `descriptors`, which then name their copies for the runtime to call.
void specialize_element_functions(llvm::Module&                             m,
                                  const std::vector<llvm::GlobalVariable*>& descriptors,
                                  DescriptorFolder&                         folder) {
    std::array<std::vector<llvm::Function*>, kElementFunctions.size()> named;
    for (size_t k = 0; k < kElementFunctions.size(); ++k) {
        llvm::Function* const generic = m.getFunction(kElementFunctions[k].name);
        if (generic == nullptr || generic->isDeclaration()) {
            continue;
        }
        std::map<CopyKey, llvm::Function*> clones =
          specialize_on_descriptor(*generic, 0, llvm::Attribute::None, gets_element_copies);
        for (llvm::GlobalVariable* ops : descriptors) {
            llvm::Function*& clone = clones[copy_key(ops)];
            if (clone == nullptr) {
                clone = clone_for_descriptor(*generic, 0, ops, llvm::Attribute::None);
            }
            named[k].push_back(clone);
        }
        for (const auto& [key, clone] : clones) {
            clone->addFnAttr(llvm::Attribute::NoUnwind);
            folder.run(*clone);
        }
        erase_unused(*generic);
    }
    for (size_t d = 0; d < descriptors.size(); ++d) {
        auto*                        init = llvm::cast<llvm::ConstantStruct>(descriptors[d]->getInitializer());
        std::vector<llvm::Constant*> fields;
        for (const llvm::Use& field : init->operands()) {
            fields.push_back(llvm::cast<llvm::Constant>(field));
        }
        for (size_t k = 0; k < kElementFunctions.size(); ++k) {
            fields[kElementFunctions[k].field] = named[k][d];
        }
        descriptors[d]->setInitializer(llvm::ConstantStruct::get(init->getType(), fields));
    }
}

} // namespace

std::span<const RuntimeSymbol> runtime_bitcode_callees() {
#define CALLEE(f)                                   \
    RuntimeSymbol {                                 \
        #f, reinterpret_cast<const void*>(&f), true \
    }
    static const std::array callees{
        CALLEE(rt_assoc_assign),     CALLEE(rt_assoc_reset),     CALLEE(rt_dynarr_assign),     CALLEE(rt_dynarr_delete),
        CALLEE(rt_gc_identity),      CALLEE(rt_key_buf_grow),    CALLEE(rt_key_encode_nested), CALLEE(rt_queue_assign),
        CALLEE(rt_queue_delete_all), CALLEE(rt_queue_drop_tail), CALLEE(rt_queue_grow),        CALLEE(rt_rand_modes_insert), CALLEE(rt_rand_modes_erase), CALLEE(rt_rand_modes_truncate),        CALLEE(rt_string_assign),
        CALLEE(rt_string_data),      CALLEE(rt_string_deinit),   CALLEE(rt_string_len)
    };
#undef CALLEE
    return callees;
}

bool link_runtime_bitcode(llvm::Module& m) {
    const std::vector<llvm::GlobalVariable*> key_tables = repeated_key_tables(m);
    const std::vector<llvm::GlobalVariable*> struct_ops = repeated_struct_descriptors(m);
    if (key_tables.empty() && struct_ops.empty() && !has_repeated_engine_call(m)) {
        return false;
    }
    const std::span<const unsigned char> image = runtime_bitcode_image();
    if (image.empty()) {
        return false;
    }
    const llvm::MemoryBufferRef buffer(llvm::StringRef(reinterpret_cast<const char*>(image.data()), image.size()),
                                       "clotho.runtime.bc");

    auto parsed = llvm::getLazyBitcodeModule(buffer, m.getContext());
    if (!parsed) {
        llvm::report_fatal_error(llvm::Twine("clotho: the embedded runtime bitcode does not parse: ") +
                                 llvm::toString(parsed.takeError()));
    }
    std::unique_ptr<llvm::Module> src = std::move(*parsed);
    const bool                    routed = route_repeated_calls(m, *src);
    // A declaration is what makes the linker bring a function.
    if (!key_tables.empty()) {
        m.getOrInsertFunction(engine_copy_name(kKeyEncoder),
                              src->getFunction(engine_copy_name(kKeyEncoder))->getFunctionType());
    }
    if (!struct_ops.empty()) {
        for (const ElementFunction& f : kElementFunctions) {
            m.getOrInsertFunction(f.name, src->getFunction(f.name)->getFunctionType());
        }
    }
    if (!routed && key_tables.empty() && struct_ops.empty()) {
        return false;
    }

    // Keep the module's triple and DataLayout, not the bitcode's.
    src->setTargetTriple(m.getTargetTriple());
    src->setDataLayout(m.getDataLayout());
    for (llvm::Function& f : *src) {
        strip_build_attributes(f);
        if (f.isDeclaration()) {
            f.setDSOLocal(false);
            assert(
              (!f.getName().starts_with("rt_") ||
               std::ranges::contains(runtime_bitcode_callees(), std::string_view(f.getName()), &RuntimeSymbol::name)) &&
              "every runtime function the image calls is a callee");
        }
    }
    // Drop build-specific module flags, ident, and TBAA metadata.
    std::vector<llvm::NamedMDNode*> metadata;
    for (llvm::NamedMDNode& node : src->named_metadata()) {
        metadata.push_back(&node);
    }
    for (llvm::NamedMDNode* node : metadata) {
        node->eraseFromParent();
    }

    const auto internalize = [](llvm::Module& dest, const llvm::StringSet<>& linked) {
        llvm::internalizeModule(dest,
                                [&linked](const llvm::GlobalValue& gv) { return !linked.contains(gv.getName()); });
    };
    if (llvm::Linker::linkModules(m, std::move(src), llvm::Linker::Flags::LinkOnlyNeeded, internalize)) {
        llvm::report_fatal_error("clotho: cannot link the embedded runtime bitcode into the design");
    }
    DescriptorFolder folder;
    apply_inlining_policy(m);
    specialize_element_functions(m, struct_ops, folder);
    specialize_key_encoders(m, key_tables, folder);
    return true;
}

} // namespace clotho::ir
