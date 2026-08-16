# Working with the slang API (v8.0)

slang is a SystemVerilog compiler library (MikePopoloski/slang). This doc is **not** an API
reference — it documents the structure, mental model, and gotchas that are *not* obvious from
reading the headers, plus a minimal working snippet for each fundamental feature.

Read this before writing slang code. Most of the bugs an LLM writes against slang come from a
handful of wrong mental models, all listed here.

---

## 1. The mental model: three layers, three namespaces

slang is layered. Code lives in different namespaces per layer, and the headers under
`include/slang/` are grouped the same way:

| Layer | Namespace | Key types | Header dir |
|-------|-----------|-----------|------------|
| Lex/parse | `slang::parsing::` | `Token`, `Lexer`, `Preprocessor`, `Parser`, `TokenKind` | `parsing/` |
| Syntax (CST) | `slang::syntax::` | `SyntaxTree`, `SyntaxNode`, `SyntaxKind`, `SyntaxVisitor`, `SyntaxRewriter`, `SyntaxPrinter` | `syntax/` |
| Semantic (AST) | `slang::ast::` | `Compilation`, `Symbol`, `Scope`, `Type`, `Expression`, `Statement`, `ASTVisitor` | `ast/` |
| Support | `slang::` (root) | `SVInt`, `ConstantValue`, `Diagnostics`, `BumpAllocator`, `Bag` | `numeric/`, `diagnostics/`, `util/` |
| Support | `slang::driver::` | `Driver`, `SourceLoader` | `driver/` |

`SourceManager` is in `slang::` (declared in `text/SourceManager.h`).

**The single biggest source-of-truth confusion:** `SyntaxKind` (a syntax-node kind) and
`TokenKind` (a token kind) are *different enums in different namespaces*. A `SyntaxNode` has a
`SyntaxKind kind`; a `Token` has a `TokenKind kind`.

### The pipeline

```
source text
  └─ syntax::SyntaxTree::fromText/fromFile  ──► SyntaxTree (CST + lex/parse diagnostics)
       └─ ast::Compilation::addSyntaxTree
            └─ ast::Compilation::getRoot()   ──► RootSymbol (AST, lazily elaborated)
                 └─ getAllDiagnostics()      ──► semantic diagnostics
```

You only need the layers you use. Pure syntax tools (formatters, linters on the CST) never
touch `Compilation`. Anything semantic (types, elaboration, constant eval) needs `Compilation`.

---

## 2. Lifetime & ownership — the rule that breaks the most code

**Every node is arena-allocated. Nodes are not individually owned and cannot outlive their
arena.**

- `SyntaxTree` owns a `BumpAllocator`. Every `SyntaxNode`/`Token` is a pointer into it. When the
  `shared_ptr<SyntaxTree>` dies, **every node pointer dangles**.
- `Compilation` *is* a `BumpAllocator` (`class Compilation : public BumpAllocator`). Every
  `Symbol`, `Type`, `Expression`, `Statement` lives in it. When `Compilation` dies, every symbol
  pointer dangles.
- `Compilation` does **not** copy the syntax. It holds the `shared_ptr<SyntaxTree>` you add, so
  the tree stays alive — but *you* must keep the `Compilation` alive for as long as you touch any
  symbol.

Consequences an LLM routinely gets wrong:

```cpp
// WRONG: returns dangling nodes
const slang::syntax::SyntaxNode& parse() {
    auto tree = slang::syntax::SyntaxTree::fromText("module m; endmodule");
    return tree->root();   // tree dies at return → reference dangles
}

// WRONG: SourceManager destroyed while tree still references it
std::shared_ptr<slang::syntax::SyntaxTree> bad() {
    slang::SourceManager localSM;                    // stack-local
    return slang::syntax::SyntaxTree::fromText("...", localSM); // tree outlives localSM → dangles
}

// RIGHT: keep the owning objects alive for the whole walk
auto tree = slang::syntax::SyntaxTree::fromText("module m; endmodule");
slang::ast::Compilation comp;
comp.addSyntaxTree(tree);
const auto& root = comp.getRoot();   // valid while `comp` (and `tree`) live
```

There is no "free this node" API. You free a whole arena by destroying its owner. Do not
`delete` nodes, symbols, or tokens.

---

## 3. Parsing

### Factory return types are inconsistent — this matters

`fromFile` returns an **error-or-tree**; `fromText` returns a **bare shared_ptr**. Mixing these
up is a common compile error.

```cpp
// from syntax/SyntaxTree.h
static TreeOrError fromFile(std::string_view path);                       // expected<shared_ptr, {error_code,string}>
static TreeOrError fromFile(std::string_view path, SourceManager&, const Bag& = {});
static std::shared_ptr<SyntaxTree> fromText(std::string_view text,
                                            std::string_view name = "source",
                                            std::string_view path = "");
static std::shared_ptr<SyntaxTree> fromText(std::string_view text, const Bag& options, ...);
static std::shared_ptr<SyntaxTree> fromBuffer(const SourceBuffer&, SourceManager&, ...);
```

`TreeOrError` is `nonstd::expected<std::shared_ptr<SyntaxTree>, std::pair<std::error_code, std::string_view>>`.
Check it before use:

```cpp
auto result = slang::syntax::SyntaxTree::fromFile("design.sv");
if (!result)
    return fmt::format("cannot open: {}", result.error().second);
std::shared_ptr<slang::syntax::SyntaxTree> tree = *result;   // or result.value()
```

`fromText` cannot fail to *open* (the text is already in hand), so it skips the error type —
syntax errors land in `tree->diagnostics()`, not in the return value.

### Accessing the parsed root

```cpp
auto tree = slang::syntax::SyntaxTree::fromText("module m; logic a; endmodule");
slang::syntax::SyntaxNode& root = tree->root();   // NOT getRoot() — that's Compilation's method
// root.kind == SyntaxKind::CompilationUnit
```

Two different "root" accessors that are easy to swap:
- `SyntaxTree::root()` → `SyntaxNode&` (the CST root, a `CompilationUnitSyntax`).
- `Compilation::getRoot()` → `const RootSymbol&` (the AST root). See §8.

### Parsing fragments, not whole files

Sharing one `BumpAllocator`/`Preprocessor` you can call `Parser::parseExpression()`,
`parseStatement()`, `parseGuess()`, etc. For most use cases this is overkill — wrap the fragment
so `fromText` parses it, or use `ScriptSession` (§9) for expression evaluation. Only drop to the
raw `Parser` when you specifically need a sub-construct without a surrounding compilation unit.

---

## 4. Diagnostics — the #1 semantic gotcha

**`tree->diagnostics()` contains ONLY lex/parse errors. It does NOT contain type errors,
undefined-name errors, or any semantic error.** Those live in
`Compilation::getAllDiagnostics()`. Reporting only the first is the most common slang mistake.

```cpp
// from syntax/SyntaxTree.h
Diagnostics& diagnostics();                  // lex + parse only
// from ast/Compilation.h
const Diagnostics& getAllDiagnostics();      // lex + parse + ALL semantic; forces full elaboration
```

Note `diagnostics()` returns a `Diagnostics&` (which is a `SmallVector<Diagnostic>`), **not** a
`std::span`. `getAllDiagnostics()` is also what *forces full elaboration* — calling it is how you
make slang actually type-check the design (see §8 on laziness).

### A `Diagnostic` has no message text by itself

A `Diagnostic` holds a `DiagCode`, a `SourceLocation`, ranges, and args — **no rendered string,
and no severity**. Text and severity come from a `DiagnosticEngine` + a `SourceManager` (for
file/line context) + a `DiagnosticClient` (for formatting). Don't try to read `diag.message` —
there is no such field.

Minimal pretty-print boilerplate:

```cpp
#include <slang/diagnostics/DiagnosticEngine.h>
#include <slang/diagnostics/TextDiagnosticClient.h>

slang::DiagnosticEngine engine(tree->sourceManager());   // engine needs the SourceManager
auto client = std::make_shared<slang::TextDiagnosticClient>();
engine.addClient(client);
for (auto& diag : tree->diagnostics())
    engine.issue(diag);
std::cout << client->getString();
```

Or the one-shot static helper:

```cpp
std::cout << slang::DiagnosticEngine::reportAll(tree->sourceManager(), tree->diagnostics());
```

For semantic diagnostics, build the engine from the **shared** `SourceManager` and feed it
`comp.getAllDiagnostics()` the same way. If you parsed with `fromText`, the manager is
`tree->sourceManager()`; for multi-file, share one `SourceManager` across all trees so locations
resolve.

### Resolving a location to file:line:col

```cpp
auto& sm = tree->sourceManager();
slang::SourceLocation loc = diag.location;
fmt::print("{}:{}:{}\n", sm.getFileName(loc), sm.getLineNumber(loc), sm.getColumnNumber(loc));
```

---

## 5. Exploring a syntax tree (CST)

### Downcasting: `as<T>()` asserts, `as_if<T>()` is the safe one

```cpp
template<typename T> T& as();        // asserts T::isKind(kind) — UB in release if wrong
template<typename T> T* as_if();     // returns nullptr if kind doesn't match
```

Never call `as<T>()` on an unchecked node. Either branch on `kind` first, or use `as_if`:

```cpp
if (auto* mod = node.as_if<slang::syntax::ModuleDeclarationSyntax>()) {
    // safe to use mod
}
// or:
if (node.kind == slang::syntax::SyntaxKind::ModuleDeclaration) {
    auto& mod = node.as<slang::syntax::ModuleDeclarationSyntax>();
}
```

### Tokens are not nodes, and trivia lives on tokens

The CST interleaves `SyntaxNode` children and `Token` children. They are accessed by **separate**
methods — there is no single "children" list:

```cpp
size_t n = node.getChildCount();
for (size_t i = 0; i < n; i++) {
    if (auto* child = node.childNode(i)) { /* a SyntaxNode */ }
    else                                 { slang::parsing::Token t = node.childToken(i); /* a Token (or empty) */ }
}
```

**Whitespace and comments ("trivia") are stored on Tokens, never on SyntaxNodes.** A node has no
trivia of its own; the leading whitespace of a subtree hangs off the first token. So:

- `Token::trivia()` → the leading whitespace/comments/directives.
- `Token::rawText()` → original lexeme; `Token::valueText()` → processed (escapes resolved). Use
  `valueText()` for identifiers/strings, `rawText()` when you need the exact source bytes.
- `SyntaxNode::toString()` / `Token::toString()` **include trivia** — round-tripping a node prints
  it with its original whitespace. This surprises people who expect a "clean" token string.

```cpp
std::string exact = node.toString();          // includes leading/trailing trivia
slang::SourceRange r = node.sourceRange();     // span in the source buffer
```

---

## 6. SyntaxVisitor (CST traversal)

CRTP visitor. Define `handle(const SomeSyntax&)` for the node types you care about; everything
else falls through to `visitDefault`, which recurses into children. **You must call
`visitDefault(node)` from your handler to keep descending** — otherwise traversal stops at that
node (which is the mechanism for pruning a subtree).

```cpp
#include <slang/syntax/SyntaxVisitor.h>
#include <slang/syntax/AllSyntax.h>

using namespace slang::syntax;

struct PortCounter : SyntaxVisitor<PortCounter> {
    int count = 0;
    void handle(const PortDeclarationSyntax& p) {
        count++;
        visitDefault(p);    // keep walking children; omit to prune
    }
};

auto tree = SyntaxTree::fromText("module m(input a, output b); endmodule");
PortCounter v;
tree->root().visit(v);      // node.visit(visitor) kicks it off
```

The visitor also dispatches tokens through `visitToken(Token)` (default no-op) — override it if
you need every token.

---

## 7. SyntaxRewriter (CST → modified CST)

`SyntaxRewriter<T>` subclasses `SyntaxVisitor`. In `handle(...)` you call `replace` / `remove` /
`insertBefore` / `insertAfter` / `insertAtFront` / `insertAtBack`; then `transform(tree)` applies
the queued edits and returns a **new** tree. The original tree is untouched.

```cpp
std::shared_ptr<SyntaxTree> transform(const std::shared_ptr<SyntaxTree>& tree,
                                      const SourceLibrary* library = nullptr);
void remove(const SyntaxNode& old);
void replace(const SyntaxNode& old, SyntaxNode& replacement);
void insertBefore(const SyntaxNode& old, SyntaxNode& newNode);
void insertAfter(const SyntaxNode& old, SyntaxNode& newNode);
void insertAtFront(const SyntaxListBase& list, SyntaxNode& newNode, Token separator = {});
void insertAtBack(const SyntaxListBase& list, SyntaxNode& newNode, Token separator = {});
```

Gotchas:

- **Edits are not in-place.** `transform()` returns a new `shared_ptr<SyntaxTree>`; keep the
  return value. If nothing changed it may hand back the original.
- The rewriter owns its **own** `BumpAllocator alloc` and a `SyntaxFactory factory`. New nodes you
  build must be allocated there. Don't mix allocators across trees.
- Easiest way to make new nodes: `parse(text)` — a protected helper that parses a snippet into
  nodes in the rewriter's arena. Build replacements from text instead of hand-constructing
  syntax.
- To copy an existing subtree before mutating it, use `deepClone(node, alloc)`.

```cpp
#include <slang/syntax/SyntaxVisitor.h>
using namespace slang::syntax;

struct Renamer : SyntaxRewriter<Renamer> {
    void handle(const ModuleHeaderSyntax& h) {
        // build a replacement from text in our own arena
        auto& repl = parse("module renamed");
        replace(h, repl);
    }
};

auto tree    = SyntaxTree::fromText("module m; endmodule");
auto newTree = Renamer().transform(tree);   // tree unchanged; newTree has the edit
std::cout << SyntaxPrinter::printFile(*newTree);
```

---

## 8. Formatting / unparsing (SyntaxPrinter)

`SyntaxPrinter` turns a node/tree back into source. Chainable setters; `str()` for the result.
`SyntaxNode::toString()` and `SyntaxPrinter` are the same machinery — the printer just exposes
options (trivia, comments, missing tokens, directives).

```cpp
#include <slang/syntax/SyntaxPrinter.h>
using namespace slang::syntax;

std::string s = SyntaxPrinter::printFile(*tree);   // convenience: whole tree, trivia included

SyntaxPrinter p;
p.setIncludeTrivia(false)     // strip whitespace/comments
 .setIncludeMissing(false)    // skip error-recovery inserted tokens (default false)
 .print(node);
std::string compact = p.str();
```

Defaults include trivia and comments, so the default output round-trips the source.

---

## 9. Compilation & AST — elaboration is LAZY

This is the second big semantic gotcha. Building a `Compilation` and calling `getRoot()` does
**not** fully analyze the design. Types, bodies, initializers, and parameter values are computed
**on demand** the first time you access them. If you never touch them, errors hiding in them are
never reported.

```cpp
slang::ast::Compilation comp;       // optionally Compilation(bag) — see §13
comp.addSyntaxTree(tree);
const slang::ast::RootSymbol& root = comp.getRoot();
```

Three ways laziness bites, and the fixes:

1. **Iterate with `scope.members()`** — it calls `ensureElaborated()` internally. Reaching for a
   raw first-member pointer skips elaboration and can give you nothing.
2. **Force evaluation by accessing the accessor:** `subroutine.getBody()`,
   `variable.getType()` / `getInitializer()`, `parameter.getValue()`. Reading the field is what
   triggers the work.
3. **`comp.getAllDiagnostics()` forces full elaboration of everything** and returns every
   semantic error. Call it once when you want the design fully checked — this is the simplest way
   to guarantee complete diagnostics.

### Walking the hierarchy

```cpp
#include <slang/ast/symbols/InstanceSymbols.h>
#include <slang/ast/symbols/VariableSymbols.h>
using namespace slang::ast;

for (const InstanceSymbol* top : comp.getRoot().topInstances) {
    // body is the elaborated scope; members() triggers elaboration
    for (const Symbol& member : top->body.members()) {
        if (auto* var = member.as_if<VariableSymbol>())
            fmt::print("var {} : {}\n", var->name, var->getType().toString());
        else if (auto* child = member.as_if<InstanceSymbol>())
            fmt::print("inst {}\n", child->name);
    }
}
```

### Symbol vs Scope, and downcasting

- `Symbol` has `kind` (a `SymbolKind`), `name`, `location`, `getSyntax()` (may be null),
  `getParentScope()`, and `as<T>()`/`as_if<T>()` like the syntax layer.
- **Some symbols are also `Scope`s** (modules, instances bodies, packages, generate blocks,
  classes…). Test with `symbol.isScope()`, then iterate `members()`. `Scope` is a mixin, not a
  `SymbolKind`. `Scope::lookupName(...)` does full hierarchical/name lookup; `Scope::find(name)`
  is a direct, non-recursive child lookup.

### Shared instance bodies — the subtle one

`InstanceSymbol::body` is an `InstanceBodySymbol&` that is **shared across all instances of the
same module with the same parameterization.** If `top` instantiates `sub` ten times, all ten
`InstanceSymbol`s point at the *same* body. Naively recursing every instance's body re-walks
identical content ten times (and can look like duplicate diagnostics). When deduplication matters,
compare `getCanonicalBody()` and skip bodies you've already visited.

---

## 10. ASTVisitor — you must opt in to expressions and statements

Unlike the syntax visitor, `ASTVisitor` is templated on **what to descend into**:

```cpp
template<typename TDerived, bool VisitStatements, bool VisitExpressions, bool VisitBad = false>
class ASTVisitor;
```

If you set `VisitExpressions=false`, the visitor never enters expression trees — so a visitor
looking for, say, every identifier reference will silently find nothing unless you pass `true`.
This trips up everyone the first time.

```cpp
#include <slang/ast/ASTVisitor.h>
using namespace slang::ast;

struct FindAdds : ASTVisitor<FindAdds, /*VisitStatements*/ true, /*VisitExpressions*/ true> {
    int adds = 0;
    void handle(const BinaryExpression& e) {
        if (e.op == BinaryOperator::Add) adds++;
        visitDefault(e);     // keep descending
    }
};

FindAdds v;
comp.getRoot().visit(v);
```

Lambda form via `makeVisitor` (each lambda's second param picks the node type):

```cpp
comp.getRoot().visit(makeVisitor(
    [](auto& self, const InstanceSymbol& i) {
        fmt::print("instance {}\n", i.name);
        self.visitDefault(i);
    }
));
```

As with the syntax visitor, **call `visitDefault(node)`** in handlers or traversal stops there.

---

## 11. Types — unwrap typedefs with getCanonicalType()

A `Type&` you pull off a symbol may be a `TypeAliasType` (a `typedef`/alias). Trait queries
should usually run on the canonical type:

```cpp
const slang::ast::Type& t = var->getType().getCanonicalType();   // strips typedefs/aliases
if (t.isIntegral()) {
    bool fourState = t.isFourState();      // logic/reg (X/Z capable) vs bit (2-state)
    auto width     = t.getBitWidth();      // 0 if not integral
}
// also: isArray(), isStruct(), isEnum(), isClass(), isSigned(), getBitstreamWidth() ($bits)
```

Forgetting `getCanonicalType()` means `isStruct()`/`getBitWidth()` etc. may answer about the
alias wrapper, not the real type.

---

## 12. Constant evaluation, SVInt, ConstantValue

### Quick eval of a snippet — ScriptSession

`ScriptSession` keeps a live `Compilation` and a scope, so it's the easiest way to evaluate
expressions/statements with state carried across calls.

```cpp
#include <slang/ast/ScriptSession.h>
using namespace slang::ast;

ScriptSession sess;
// NB: ConstantValue lives in namespace `slang::`, NOT `slang::ast::` —
// `using namespace slang::ast` does not bring it in. Qualify it.
slang::ConstantValue a = sess.eval("byte b = 8'd40;");   // declarations persist
slang::ConstantValue r = sess.eval("b + 2");             // → 42
fmt::print("{}\n", r.toString());
```

### ConstantValue is a tagged variant — test before extracting

It holds one of: monostate(bad) / `SVInt` / real / shortreal / null / unpacked elements / string /
map / queue / union. **Test, then extract** — the extractors throw on the wrong alternative.

```cpp
if (r.bad()) { /* not a constant / eval failed */ }
else if (r.isInteger())  { const slang::SVInt& i = r.integer(); }
else if (r.isReal())     { double d = r.real(); }
else if (r.isString())   { const std::string& s = r.str(); }
else if (r.isUnpacked()) { for (auto& e : r.elements()) {} }

bool truthy = r.isTrue();                    // SV truthiness (false if X/Z present)
slang::ConstantValue asI = r.convertToInt(); // coercions return a new ConstantValue
```

### SVInt — arbitrary-width 4-state integer, NOT an int

`SVInt` models any bit width and per-bit X/Z. Extracting a machine integer can fail (too wide, or
has unknowns), so `as<T>()` returns `std::optional`:

```cpp
slang::SVInt v(32, 42u, /*isSigned*/ false);
if (v.hasUnknown()) { /* contains X or Z */ }
if (auto n = v.as<uint64_t>())                // std::optional<uint64_t>
    fmt::print("{}\n", *n);
std::string hex = v.toString(slang::LiteralBase::Hex);
auto parsed = slang::SVInt::fromString("8'hFF");
```

Don't treat an `SVInt` like `int`: comparisons, width, and X/Z all differ from native arithmetic.

---

## 13. Dumping the AST as JSON (ASTSerializer)

Useful for debugging and for feeding structure to other tools. Pair an `ASTSerializer` with a
`JsonWriter`:

```cpp
#include <slang/ast/ASTSerializer.h>
#include <slang/text/Json.h>
using namespace slang::ast;

slang::JsonWriter writer;
writer.setPrettyPrint(true);
ASTSerializer serializer(comp, writer);

serializer.startObject();
serializer.writeProperty("design");
serializer.serialize(comp.getRoot());
serializer.endObject();

std::cout << writer.view();   // the JSON string
```

---

## 14. The Driver — the entry point LLMs skip

For a CLI-style "compile these files and report errors" tool, **do not hand-wire SyntaxTree +
Compilation + DiagnosticEngine + SourceManager yourself.** `slang::driver::Driver` already
coordinates source loading, multi-file compilation, options, and diagnostic formatting. The
header even documents the canonical sequence:

```cpp
#include <slang/driver/Driver.h>

int main(int argc, char** argv) {
    slang::driver::Driver driver;
    driver.addStandardArgs();                          // --define, -I, --top, etc.
    if (!driver.parseCommandLine(argc, argv)) return 1;
    if (!driver.processOptions())              return 1;
    if (!driver.parseAllSources())             return 1;

    driver.reportParseDiags();                         // prints lex/parse diagnostics

    auto compilation = driver.createCompilation();     // std::unique_ptr<ast::Compilation>
    bool ok = driver.reportCompilation(*compilation, /*quiet*/ false);  // elaborate + report semantic
    return ok ? 0 : 1;
}
```

These methods are `[[nodiscard]]` — check the bools. `createCompilation()` returns a
`unique_ptr<ast::Compilation>` that owns the AST; keep it alive while you inspect symbols.

---

## 15. Options via Bag — a type-indexed container

slang passes configuration through `slang::Bag`, a heterogeneous map keyed by C++ type (backed by
`std::any`). You don't pass option flags positionally — you `set` whole option structs, then hand
the `Bag` to `SyntaxTree::fromText/fromFile` or `Compilation`'s constructor.

```cpp
#include <slang/util/Bag.h>
#include <slang/ast/Compilation.h>
#include <slang/parsing/Parser.h>          // ParserOptions
#include <slang/parsing/Preprocessor.h>    // PreprocessorOptions

slang::Bag options;
options.set(slang::parsing::ParserOptions{ /* ... */ });
options.set(slang::ast::CompilationOptions{ /* ... */ });

auto tree = slang::syntax::SyntaxTree::fromText(src, options);
slang::ast::Compilation comp(options);
comp.addSyntaxTree(tree);
```

`bag.get<T>()` returns `const T*` (null if unset); `bag.insertOrGet<T>()` default-constructs on
demand. There's exactly one slot per type, so you can't put two `ParserOptions` in one Bag.
`Driver::createOptionBag()` builds a fully-populated Bag from parsed CLI args.

---

## 16. Gotcha quick-reference

| Symptom / mistake | Reality |
|---|---|
| Only `tree->diagnostics()` reported | That's lex/parse only. Semantic errors are in `Compilation::getAllDiagnostics()`. |
| `diag.message` doesn't exist | A `Diagnostic` has no text/severity. Render via `DiagnosticEngine` + `DiagnosticClient` + `SourceManager`. |
| Nodes dangle after a function returns | Nodes are arena-allocated; keep the owning `SyntaxTree`/`Compilation` alive. |
| `getRoot()` doesn't find type errors | Elaboration is lazy. Call `getAllDiagnostics()` or access `getType()`/`getBody()`/`members()`. |
| Visitor finds no expressions | `ASTVisitor<…, VisitExpressions=false>`. Pass `true`. |
| Traversal stops too early | Handler didn't call `visitDefault(node)`. |
| `as<T>()` crashes in release | It only asserts. Use `as_if<T>()` or check `kind` first. |
| `SyntaxKind` vs `TokenKind` mismatch | Different enums/namespaces; `SyntaxNode.kind` is `SyntaxKind`, `Token.kind` is `TokenKind`. |
| Trivia/comments "missing" from a node | Trivia lives on `Token`s, not `SyntaxNode`s. |
| `fromFile` won't assign to `shared_ptr` | It returns `TreeOrError`; deref/`.value()` it. `fromText` returns the `shared_ptr` directly. |
| Rewriter "didn't change anything" | Edits aren't in-place; use the tree returned by `transform()`. |
| Same module body walked many times | `InstanceSymbol::body` is shared across instances; dedup via `getCanonicalBody()`. |
| `getBitWidth()`/`isStruct()` wrong on a typedef | Call `getCanonicalType()` first. |
| `SVInt` arithmetic surprises | It's arbitrary-width 4-state; extract with `as<T>()` → `std::optional`. |
| `ConstantValue` unresolved under `using namespace slang::ast` | It's `slang::ConstantValue` (root namespace), like `SVInt`/`Diagnostics`. Qualify it. |
| Re-implementing a compile loop | Use `slang::driver::Driver`. |
| Passing option flags positionally | Options go through `slang::Bag` (type-keyed). |
