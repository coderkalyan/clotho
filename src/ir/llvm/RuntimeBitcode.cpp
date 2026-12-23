
#include "ir/llvm/RuntimeBitcode.h"

#include "ir/llvm/LlvmBuilder.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <compare>
#include <map>
#include <string>
#include <string_view>
#include <vector>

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
constexpr std::array<Specialized, 3> kSpecialized = {
    Specialized{ "rt_queue_insert", 1 },
    Specialized{ "rt_queue_delete_idx", 1 },
    Specialized{ "rt_queue_append_range", 2 },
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

// Must match rt_key_table and rt_key_field in Runtime.h and RuntimeAbi.cpp.
constexpr unsigned kTableEncodeField = 0;
constexpr unsigned kTableFieldsField = 1;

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
            const auto* rows = llvm::cast<llvm::GlobalVariable>(table->getInitializer()->getOperand(kTableFieldsField));
            for (const llvm::Use& row : rows->getInitializer()->operands()) {
                const auto* kind =
                  llvm::cast<llvm::ConstantInt>(llvm::cast<llvm::Constant>(row)->getAggregateElement(0u));
                if (kind->getZExtValue() <= rt_key_field_string) {
                    tables.push_back(table);
                    break;
                }
            }
        }
    }
    return tables;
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
llvm::Function* clone_for_descriptor(llvm::Function&       generic,
                                     unsigned              descriptor_param,
                                     llvm::GlobalVariable* ops,
                                     bool                  keep_param = false) {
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
    // Leave descriptor-specialized copies out of line so call sites share them.
    clone->addFnAttr(llvm::Attribute::NoInline);
    return clone;
}

// Must match rt_elem_ops in Runtime.h and RuntimeAbi.cpp.
constexpr unsigned kDescriptorKindField   = 0;
constexpr unsigned kDescriptorStrideField = 2;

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
    assert(init->getNumOperands() > kDescriptorStrideField && "a descriptor has every rt_elem_ops field");
    const uint64_t kind = llvm::cast<llvm::ConstantInt>(init->getOperand(kDescriptorKindField))->getZExtValue();
    if (kind != rt_elem_pod) {
        return { ops, 0 };
    }
    return { nullptr, llvm::cast<llvm::ConstantInt>(init->getOperand(kDescriptorStrideField))->getZExtValue() };
}

void specialize_on_descriptor(llvm::Function& generic, unsigned descriptor_param) {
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
        if (ops == nullptr) {
            continue;
        }
        llvm::Function*& clone = clones[copy_key(ops)];
        if (clone == nullptr) {
            clone = clone_for_descriptor(generic, descriptor_param, ops);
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
    if (generic.use_empty()) {
        generic.eraseFromParent();
    }
}

// Folds the table a copy of the encoder was made for. The loop over the fields is unrolled
// while its body is still one call, and inlining each call then copies only what its field
// needs. The baseline pipeline has no loop passes, so none of this waits for the design's own.
class KeyTableFolder {
public:
    KeyTableFolder() {
        pb_.registerModuleAnalyses(mam_);
        pb_.registerCGSCCAnalyses(cgam_);
        pb_.registerFunctionAnalyses(fam_);
        pb_.registerLoopAnalyses(lam_);
        pb_.crossRegisterProxies(lam_, fam_, cgam_, mam_);
        llvm::cantFail(pb_.parsePassPipeline(unroll_, "loop(loop-unroll-full)"));
        llvm::cantFail(pb_.parsePassPipeline(fold_,
                                             "sroa,loop(loop-unroll-full),early-cse<memssa>,"
                                             "instcombine<no-verify-fixpoint>,simplifycfg"));
    }

    void run(llvm::Function& encoder) {
        unroll_.run(encoder, fam_);
        std::vector<llvm::CallBase*> fields;
        for (llvm::BasicBlock& block : encoder) {
            for (llvm::Instruction& inst : block) {
                auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
                if (call != nullptr && call->getCalledFunction() != nullptr &&
                    !call->getCalledFunction()->isDeclaration()) {
                    fields.push_back(call);
                }
            }
        }
        for (llvm::CallBase* call : fields) {
            llvm::InlineFunctionInfo info;
            const auto               result = llvm::InlineFunction(*call, info);
            assert(result.isSuccess() && "the encoder of a field can be inlined");
            (void)result;
        }
        fam_.invalidate(encoder, llvm::PreservedAnalyses::none());
        fold_.run(encoder, fam_);
        fam_.clear(encoder, encoder.getName());
    }

private:
    llvm::PassBuilder             pb_;
    llvm::LoopAnalysisManager     lam_;
    llvm::FunctionAnalysisManager fam_;
    llvm::CGSCCAnalysisManager    cgam_;
    llvm::ModuleAnalysisManager   mam_;
    llvm::FunctionPassManager     unroll_;
    llvm::FunctionPassManager     fold_;
};

void specialize_key_encoders(llvm::Module& m, const std::vector<llvm::GlobalVariable*>& tables) {
    llvm::Function* generic = m.getFunction(engine_copy_name(kKeyEncoder));
    if (generic == nullptr) {
        assert(tables.empty() && "the encoder is linked for the tables that want a copy");
        return;
    }
    KeyTableFolder folder;
    for (llvm::GlobalVariable* table : tables) {
        auto*                        init = llvm::cast<llvm::ConstantStruct>(table->getInitializer());
        std::vector<llvm::Constant*> fields;
        for (const llvm::Use& field : init->operands()) {
            fields.push_back(llvm::cast<llvm::Constant>(field));
        }
        llvm::Function* const encoder = clone_for_descriptor(*generic, 0, table, /*keep_param=*/true);
        encoder->setAttributes(generic->getAttributes());
        folder.run(*encoder);
        fields[kTableEncodeField] = encoder;
        table->setInitializer(llvm::ConstantStruct::get(init->getType(), fields));
    }
    generic->eraseFromParent();
}

void apply_inlining_policy(llvm::Module& m) {
    for (const std::string_view name : kInlined) {
        if (llvm::Function* f = m.getFunction(engine_copy_name(name)); f != nullptr && !f->isDeclaration()) {
            f->addFnAttr(llvm::Attribute::AlwaysInline);
        }
    }
    for (const Specialized& s : kSpecialized) {
        if (llvm::Function* f = m.getFunction(engine_copy_name(s.name)); f != nullptr && !f->isDeclaration()) {
            specialize_on_descriptor(*f, s.descriptor_param);
        }
    }
}

} // namespace

std::span<const RuntimeSymbol> runtime_bitcode_callees() {
#define CALLEE(f)                                   \
    RuntimeSymbol {                                 \
        #f, reinterpret_cast<const void*>(&f), true \
    }
    static const std::array callees{ CALLEE(rt_gc_identity),     CALLEE(rt_key_buf_grow), CALLEE(rt_key_encode_nested),
                                     CALLEE(rt_queue_drop_tail), CALLEE(rt_queue_grow),   CALLEE(rt_string_data),
                                     CALLEE(rt_string_len) };
#undef CALLEE
    return callees;
}

bool link_runtime_bitcode(llvm::Module& m) {
    const std::vector<llvm::GlobalVariable*> key_tables = repeated_key_tables(m);
    if (key_tables.empty() && !has_repeated_engine_call(m)) {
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
    if (!key_tables.empty()) {
        // The declaration is what makes the linker bring the encoder.
        m.getOrInsertFunction(engine_copy_name(kKeyEncoder),
                              src->getFunction(engine_copy_name(kKeyEncoder))->getFunctionType());
    } else if (!routed) {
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
    apply_inlining_policy(m);
    specialize_key_encoders(m, key_tables);
    return true;
}

} // namespace clotho::ir
