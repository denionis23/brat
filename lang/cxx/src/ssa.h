#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ast.h"

namespace ssa {
using Val = uint32_t;
using Blk = uint32_t;
constexpr Val NoVal = UINT32_MAX;
constexpr Blk NoBlk = UINT32_MAX;

enum class Ty : uint8_t { I64, Bool, Vec };

enum class Op : uint8_t {
    Const, Undef,
    Add, Sub, Mul, Div, Mod, BitAnd, BitOr, BitXor, Shl, Shr,
    Neg, BitNot,
    Eq, Ne, Lt, Le, Gt, Ge, Not,
    Zext,
    Len, Load, Store, Call, Print,
};

constexpr bool is_cmp(Op op) { return op >= Op::Eq && op <= Op::Ge; }

constexpr std::string_view symbol(Op op) {
    switch (op) {
    case Op::Add: return "+";
    case Op::Sub: return "-";
    case Op::Mul: return "*";
    case Op::Div: return "/";
    case Op::Mod: return "%";
    case Op::BitAnd: return "&";
    case Op::BitOr: return "|";
    case Op::BitXor: return "^";
    case Op::Shl: return "<<";
    case Op::Shr: return ">>";
    case Op::Eq: return "==";
    case Op::Ne: return "!=";
    case Op::Lt: return "<";
    case Op::Le: return "<=";
    case Op::Gt: return ">";
    case Op::Ge: return ">=";
    default: return {};
    }
}

struct Inst {
    Op op;
    Ty ty = Ty::I64;
    Val res = NoVal;
    Val a = NoVal, b = NoVal, c = NoVal;
    int64_t imm = 0;
    std::string sym;
    std::vector<Val> args;
    const Expr *ex = nullptr;
    const Stmt *st = nullptr;
    int line = 0;
};

struct Edge {
    Blk to = NoBlk;
    std::vector<Val> args;
};

struct Term {
    enum Kind : uint8_t { None, Jmp, Br, Ret } k = None;
    Val val = NoVal;
    Edge t, f;
};

struct Block {
    std::vector<Val> params;
    std::vector<Inst> insts;
    Term term;
};

struct Func {
    std::string name;
    std::vector<Block> blocks;
    std::vector<Ty> ty;
    std::vector<std::string> label;
};

[[nodiscard]] bool lower(const std::string &name, const std::vector<Param> &params,
           const std::set<std::string> &vec_params, const std::vector<StmtP> &body, Func &out);

[[nodiscard]] std::vector<Blk> rpo(const Func &f);
[[nodiscard]] std::vector<std::vector<Blk>> preds(const Func &f);

[[nodiscard]] std::string verify(const Func &f);
}
