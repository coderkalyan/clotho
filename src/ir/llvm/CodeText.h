// The code of a lowered group in the form two lowerings of it are compared by
// (DesignEmitter::verify_shared_group).

#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <llvm/IR/Function.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/ModuleSlotTracker.h>

namespace clotho::ir::backend {

// The text of a function as LLVM prints it, and a canonicalized form where the function's own
// name, its private constants, named struct types, attribute group numbers, and the backend's
// per-module helpers are replaced by what they represent, so equal code compares equal.
class CodeText {
public:
    using Helpers = ankerl::unordered_dense::set<const llvm::Function*>;

    std::vector<std::string> raw;
    std::vector<std::string> canon;

    CodeText(llvm::Function* fn, const Helpers& helpers);

    std::string joined() const;
    // Where `own` first differs from `shared`: the printed lines and, where the canonical forms
    // differ, what they differ on.
    static std::string difference(const CodeText& shared, const CodeText& own);

private:
    static constexpr unsigned max_depth = 8;

    llvm::Function*                                    fn_;
    llvm::ModuleSlotTracker                            mst_;
    const Helpers&                                     module_helpers_;
    std::string                                        own_;       // the function's name as the text spells it
    std::string                                        own_name_;  // and as it is
    std::map<std::string, const llvm::GlobalVariable*> constants_; // by the name the text spells
    std::map<std::string, const llvm::Function*>       helpers_;   // by the name the text spells
    std::map<std::string, std::string>                 content_;   // constants_ and helpers_ by what they hold
    std::map<const llvm::StructType*, std::string>     types_;

    std::string operand_token(const llvm::Value* v);
    void        gather(const llvm::Constant* c, ankerl::unordered_dense::set<const llvm::Constant*>& seen);
    std::string rewrite(std::string_view text, unsigned depth);
    std::string token(std::string_view tok, unsigned depth);
    std::string type_token(const llvm::StructType* st, unsigned depth);
};

} // namespace clotho::ir::backend
