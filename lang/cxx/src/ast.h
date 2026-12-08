#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

enum class Mode : uint8_t { Ref, Mut, Move };

const char *mode_str(Mode m);
std::optional<Mode> mode_of(const std::string &s);

enum class EK : uint8_t {
    Num, Str, RStr, Bool, None, Var, Bin, Un, Call, MCall, Field, Idx, VecLit,
    MapLit, StructLit, Closure, Quest, Move, Or, ParFor,
};

enum class SK : uint8_t {
    Let, LetTmp, Set, SetIdx, SetField, Expr, Block, If, While, ForRange, ForIter,
    Return, Break, Continue, Spawn, Scope, Unsafe, Defer, Try, Fn, ExportFn, Impl,
    Trait, Enum, Struct, Pub, PubUse, Import, Extern, ExternStruct,
};

enum class PK : uint8_t { Wild, None, Lit, Bind, Variant, Struct };

struct Expr;
struct Stmt;
struct Pat;
struct FnDecl;

using ExprP = std::unique_ptr<Expr>;
using StmtP = std::unique_ptr<Stmt>;
using PatP = std::unique_ptr<Pat>;

struct Param {
    std::string name;
    Mode mode = Mode::Ref;
    std::optional<std::string> ann;
    ExprP def;

    Param() = default;
    Param(Param &&) noexcept = default;
    Param &operator=(Param &&) noexcept = default;
    Param(const Param &other);
    Param &operator=(const Param &other);
};

struct SigParam {
    std::string name;
    Mode mode = Mode::Ref;
    std::optional<std::string> ann;
};

struct Sig {
    std::string name;
    std::vector<SigParam> params;
    std::optional<std::string> ret;
};

struct FnDecl {
    std::optional<std::string> name;
    std::vector<Param> params;
    std::vector<StmtP> body;
    std::vector<std::string> tparams;
    std::optional<std::string> ret;
};

struct Variant {
    std::string name;
    std::vector<std::string> fields;
    std::vector<std::optional<std::string>> field_anns;
};

struct StructField {
    std::string name;
    std::optional<std::string> ann;
};

struct ExternDecl {
    std::optional<std::string> lib;
    std::string name;
    std::vector<Param> params;
    std::optional<std::string> ret;
    std::optional<std::string> varargs;
    bool owned = false;
    bool checked = false;
    std::vector<std::string> effects;
    std::vector<std::string> contracts;
};

struct Expr {
    EK k;
    int64_t i = 0;
    double f = 0;
    bool is_float = false;
    bool flag = false;
    std::string a;
    std::string b;
    std::vector<ExprP> kids;
    std::vector<std::string> names;
    std::unique_ptr<FnDecl> fn;
};

struct Stmt {
    SK k;
    int line = 0;
    std::string a;
    std::optional<std::string> ann;
    bool mut = false;
    bool konst = false;
    bool from_match = false;
    bool pat_uncond = false;
    int pat_arity = -1;
    ExprP e1, e2, e3;
    std::vector<StmtP> body, body2;
    StmtP els;
    std::vector<Param> params;
    std::vector<std::string> names;
    std::vector<Variant> variants;
    std::vector<FnDecl> fns;
    std::vector<Sig> sigs;
    std::vector<StructField> fields;
    std::optional<std::string> opt1;
    ExternDecl ext;
};

ExprP clone_expr(const Expr &e);
StmtP clone_stmt(const Stmt &s);
FnDecl clone_fn(const FnDecl &f);

struct Pat {
    PK k;
    std::string a;
    ExprP lit;
    std::vector<PatP> subs;
    std::vector<std::string> names;
    bool mut = false;
    bool open = false;
};

ExprP mk_num(int64_t v);
ExprP mk_float(double v);
ExprP mk_str(std::string v);
ExprP mk_rstr(std::string v);
ExprP mk_bool(bool v);
ExprP mk_none();
ExprP mk_var(std::string v);
ExprP mk_bin(const char *op, ExprP l, ExprP r);
ExprP mk_un(const char *op, ExprP x);
ExprP mk_call(std::string name, std::vector<ExprP> args);
ExprP mk_mcall(ExprP obj, std::string meth, std::vector<ExprP> args);
ExprP mk_field(ExprP obj, std::string name);
ExprP mk_idx(ExprP obj, ExprP ix);
ExprP mk_veclit(std::vector<ExprP> items);
ExprP mk_quest(ExprP x);
ExprP mk_move(ExprP x);
ExprP mk_or(ExprP l, ExprP r);

StmtP mk_let(std::string name, ExprP init, bool mut, bool konst,
             std::optional<std::string> ann);
StmtP mk_let_tmp(std::string name, ExprP init, bool mut);
StmtP mk_expr(ExprP e);
StmtP mk_block(std::vector<StmtP> v);
StmtP mk_if(ExprP cond, std::vector<StmtP> then_body, std::optional<StmtP> els);
StmtP mk_while(ExprP cond, std::vector<StmtP> body);

std::string dump(const std::vector<StmtP> &prog);
void print_expr(const Expr &e, std::string &out);
std::string pat_text(const Pat &p);
std::string repr_f64(double v);

using StmtView = std::vector<const Stmt *>;

inline StmtView stmt_view(const std::vector<StmtP> &body) {
    StmtView out;
    out.reserve(body.size());
    for (const auto &s : body) out.push_back(s.get());
    return out;
}

inline StmtView stmt_else_of(const Stmt &s) {
    if (!s.els) return {};
    if (s.els->k == SK::Block) return stmt_view(s.els->body);
    return {s.els.get()};
}

template <class F> void each_stmt_expr(const Stmt &s, F &&f) {
    for (const Expr *e : {s.e1.get(), s.e2.get(), s.e3.get()})
        if (e) f(*e);
}

template <class F> void each_child_stmt(const Stmt &s, F &&f) {
    for (const auto *block : {&s.body, &s.body2})
        for (const auto &c : *block)
            if (c) f(*c);
    if (s.els) f(*s.els);
}

template <class F> void walk_stmts(const Stmt &s, F &&f) {
    f(s);
    each_child_stmt(s, [&](const Stmt &c) { walk_stmts(c, f); });
}

inline bool is_decl_stmt(SK k) {
    return k == SK::Fn || k == SK::Impl || k == SK::Trait || k == SK::Enum ||
           k == SK::Struct || k == SK::Extern || k == SK::ExternStruct ||
           k == SK::ExportFn;
}

