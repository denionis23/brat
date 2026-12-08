#include "ssa.h"

#include <algorithm>
#include <map>
#include <optional>

namespace ssa {
namespace {
struct PredRef {
    Blk from;
    bool on_f;
};

struct Lowerer {
    Func &f;
    std::map<std::string, Val> vecs;
    std::map<std::string, int> var_id;
    std::vector<Ty> var_ty;
    std::vector<std::string> var_name;
    std::vector<std::map<Blk, Val>> cur_def;
    std::vector<std::vector<PredRef>> preds;
    std::vector<char> sealed;
    std::vector<std::vector<std::pair<int, Val>>> incomplete;
    std::vector<Val> alias;
    std::vector<std::vector<Val>> users;
    std::vector<uint32_t> pidx;
    std::vector<Blk> pblk;
    std::vector<std::pair<Blk, Blk>> loops;
    Blk cur = 0;
    int line = 0;
    bool bad = false;

    explicit Lowerer(Func &out) : f(out) {}

    Blk new_blk() {
        f.blocks.emplace_back();
        preds.emplace_back();
        sealed.push_back(0);
        incomplete.emplace_back();
        return static_cast<Blk>(f.blocks.size() - 1);
    }

    Val new_val(Ty t, std::string label = {}) {
        f.ty.push_back(t);
        f.label.push_back(std::move(label));
        alias.push_back(NoVal);
        users.emplace_back();
        pidx.push_back(0);
        pblk.push_back(NoBlk);
        return static_cast<Val>(f.ty.size() - 1);
    }

    Val new_param(Blk b, Ty t, std::string label = {}) {
        Val v = new_val(t, std::move(label));
        pidx[v] = static_cast<uint32_t>(f.blocks[b].params.size());
        pblk[v] = b;
        f.blocks[b].params.push_back(v);
        return v;
    }

    Val resolve(Val v) {
        while (alias[v] != NoVal) v = alias[v];
        return v;
    }

    Val inst(Op op, Ty ty, Val a = NoVal, Val b = NoVal, int64_t imm = 0) {
        Inst in;
        in.op = op;
        in.ty = ty;
        in.a = a;
        in.b = b;
        in.imm = imm;
        in.line = line;
        in.res = new_val(ty);
        f.blocks[cur].insts.push_back(std::move(in));
        return f.blocks[cur].insts.back().res;
    }

    Val konst(int64_t c, Ty t = Ty::I64) { return inst(Op::Const, t, NoVal, NoVal, c); }

    Val undef_in(Blk b, Ty t) {
        Inst in;
        in.op = Op::Undef;
        in.ty = t;
        in.res = new_val(t);
        Val r = in.res;
        f.blocks[b].insts.insert(f.blocks[b].insts.begin(), std::move(in));
        return r;
    }

    Edge &edge_of(const PredRef &p) {
        Term &t = f.blocks[p.from].term;
        return p.on_f ? t.f : t.t;
    }

    void set_arg(const PredRef &p, uint32_t idx, Val v) {
        Edge &e = edge_of(p);
        if (e.args.size() <= idx) e.args.resize(idx + 1, NoVal);
        e.args[idx] = v;
    }

    void jmp(Blk to, std::vector<Val> args = {}) {
        Term &t = f.blocks[cur].term;
        t.k = Term::Jmp;
        t.t = Edge{to, std::move(args)};
        preds[to].push_back({cur, false});
        cur = NoBlk;
    }

    void br(Val c, Blk tt, Blk ff, std::vector<Val> targs = {}, std::vector<Val> fargs = {}) {
        Term &t = f.blocks[cur].term;
        t.k = Term::Br;
        t.val = c;
        t.t = Edge{tt, std::move(targs)};
        t.f = Edge{ff, std::move(fargs)};
        preds[tt].push_back({cur, false});
        preds[ff].push_back({cur, true});
        cur = NoBlk;
    }

    void ret(Val v) {
        Term &t = f.blocks[cur].term;
        t.k = Term::Ret;
        t.val = v;
        cur = NoBlk;
    }

    int var_of(const std::string &name, Ty t) {
        auto it = var_id.find(name);
        if (it == var_id.end()) {
            it = var_id.emplace(name, static_cast<int>(var_ty.size())).first;
            var_ty.push_back(t);
            var_name.push_back(name);
            cur_def.emplace_back();
        } else if (var_ty[it->second] != t) {
            bad = true;
        }
        return it->second;
    }

    void write(const std::string &name, Val v) {
        if (v == NoVal) return;
        if (f.ty[v] == Ty::Vec) {
            bad = true;
            return;
        }
        cur_def[var_of(name, f.ty[v])][cur] = v;
    }

    Val read(const std::string &name) {
        auto it = var_id.find(name);
        if (it == var_id.end()) {
            bad = true;
            return NoVal;
        }
        return read_var(it->second, cur);
    }

    Val read_var(int var, Blk b) {
        auto it = cur_def[var].find(b);
        return it != cur_def[var].end() ? resolve(it->second) : read_rec(var, b);
    }

    Val read_rec(int var, Blk b) {
        std::vector<Blk> chain;
        Val v = NoVal;
        for (;;) {
            auto it = cur_def[var].find(b);
            if (it != cur_def[var].end()) {
                v = resolve(it->second);
                break;
            }
            chain.push_back(b);
            if (sealed[b] && preds[b].size() == 1) {
                b = preds[b][0].from;
                continue;
            }
            chain.pop_back();
            if (!sealed[b]) {
                v = new_param(b, var_ty[var], var_name[var]);
                incomplete[b].push_back({var, v});
            } else if (preds[b].empty()) {
                v = undef_in(b, var_ty[var]);
            } else {
                v = new_param(b, var_ty[var], var_name[var]);
                cur_def[var][b] = v;
                v = add_operands(var, v);
            }
            cur_def[var][b] = v;
            break;
        }
        for (Blk c : chain) cur_def[var][c] = v;
        return v;
    }

    Val add_operands(int var, Val phi) {
        const Blk b = pblk[phi];
        for (size_t i = 0; i < preds[b].size(); i++) {
            const PredRef p = preds[b][i];
            Val a = read_var(var, p.from);
            if (f.ty[a] != f.ty[phi]) bad = true;
            set_arg(p, pidx[phi], a);
            users[a].push_back(phi);
        }
        return try_remove_trivial(phi);
    }

    Val try_remove_trivial(Val phi) {
        const Blk b = pblk[phi];
        Val same = NoVal;
        for (const PredRef &p : preds[b]) {
            const Edge &e = edge_of(p);
            if (e.args.size() <= pidx[phi] || e.args[pidx[phi]] == NoVal) return phi;
            Val op = resolve(e.args[pidx[phi]]);
            if (op == same || op == phi) continue;
            if (same != NoVal) return phi;
            same = op;
        }
        if (same == NoVal) same = undef_in(b, f.ty[phi]);
        alias[phi] = same;
        const std::vector<Val> us = users[phi];
        for (Val u : us)
            if (u != phi && alias[u] == NoVal) try_remove_trivial(u);
        return same;
    }

    void seal(Blk b) {
        sealed[b] = 1;
        for (size_t i = 0; i < incomplete[b].size(); i++)
            add_operands(incomplete[b][i].first, incomplete[b][i].second);
        incomplete[b].clear();
    }

    Val coerce(Val v) {
        if (v == NoVal || f.ty[v] == Ty::I64) return v;
        if (f.ty[v] == Ty::Bool) return inst(Op::Zext, Ty::I64, v);
        bad = true;
        return NoVal;
    }

    Val truthy(Val v) {
        if (v == NoVal || f.ty[v] == Ty::Bool) return v;
        if (f.ty[v] == Ty::I64) return inst(Op::Ne, Ty::Bool, v, konst(0));
        bad = true;
        return NoVal;
    }

    bool boolish(const Expr &e) {
        switch (e.k) {
        case EK::Bool: return true;
        case EK::Move: return boolish(*e.kids[0]);
        case EK::Un: return e.a == "!";
        case EK::Var: {
            auto it = var_id.find(e.a);
            return it != var_id.end() && var_ty[it->second] == Ty::Bool;
        }
        case EK::Bin:
            if (e.a == "&&" || e.a == "||") return boolish(*e.kids[0]) && boolish(*e.kids[1]);
            return e.a == "<" || e.a == "<=" || e.a == ">" || e.a == ">=" || e.a == "==" ||
                   e.a == "!=";
        default: return false;
        }
    }

    static std::optional<Op> binop(std::string_view sym) {
        static constexpr Op ops[] = {Op::Add, Op::Sub, Op::Mul, Op::Div, Op::Mod, Op::BitAnd,
                                     Op::BitOr, Op::BitXor, Op::Shl, Op::Shr, Op::Eq, Op::Ne,
                                     Op::Lt, Op::Le, Op::Gt, Op::Ge};
        for (Op op : ops)
            if (symbol(op) == sym) return op;
        return std::nullopt;
    }

    Val vec_of(const Expr &e) {
        if (e.k == EK::Var) {
            auto it = vecs.find(e.a);
            if (it != vecs.end()) return it->second;
        }
        bad = true;
        return NoVal;
    }

    Val logical(const Expr &e) {
        const bool is_and = e.a == "&&";
        const Ty rt = boolish(e) ? Ty::Bool : Ty::I64;
        Val a = expr(*e.kids[0]);
        if (a == NoVal) return NoVal;
        const Val c = truthy(a);
        if (rt == Ty::I64) a = coerce(a);
        if (c == NoVal || a == NoVal || f.ty[a] != rt) {
            bad = true;
            return NoVal;
        }
        const Blk rhs = new_blk(), join = new_blk();
        const Val res = new_param(join, rt);
        if (is_and) br(c, rhs, join, {}, {a});
        else br(c, join, rhs, {a}, {});
        seal(rhs);
        cur = rhs;
        Val b = expr(*e.kids[1]);
        if (b == NoVal) return NoVal;
        if (rt == Ty::I64) b = coerce(b);
        if (b == NoVal || f.ty[b] != rt) {
            bad = true;
            return NoVal;
        }
        jmp(join, {b});
        seal(join);
        cur = join;
        return res;
    }

    Val expr(const Expr &e) {
        if (bad) return NoVal;
        switch (e.k) {
        case EK::Num:
            if (e.is_float) break;
            return konst(e.i);
        case EK::Bool:
            return konst(e.flag ? 1 : 0, Ty::Bool);
        case EK::Var:
            if (vecs.count(e.a)) break;
            return read(e.a);
        case EK::Move:
            return expr(*e.kids[0]);
        case EK::Un: {
            Val x = expr(*e.kids[0]);
            if (x == NoVal) return NoVal;
            if (e.a == "!") return f.ty[x] == Ty::Bool ? inst(Op::Not, Ty::Bool, x)
                                                        : inst(Op::Eq, Ty::Bool, coerce(x), konst(0));
            x = coerce(x);
            if (x == NoVal) return NoVal;
            if (e.a == "-") return inst(Op::Neg, Ty::I64, x);
            if (e.a == "~") return inst(Op::BitNot, Ty::I64, x);
            break;
        }
        case EK::Bin: {
            if (e.a == "&&" || e.a == "||") return logical(e);
            const auto op = binop(e.a);
            if (!op) break;
            Val a = coerce(expr(*e.kids[0]));
            if (a == NoVal) return NoVal;
            Val b = coerce(expr(*e.kids[1]));
            if (b == NoVal) return NoVal;
            Val r = inst(*op, is_cmp(*op) ? Ty::Bool : Ty::I64, a, b);
            if (*op == Op::Div || *op == Op::Mod) f.blocks[cur].insts.back().ex = &e;
            return r;
        }
        case EK::Idx: {
            if (e.kids.size() != 2) break;
            Val v = vec_of(*e.kids[0]);
            if (v == NoVal) return NoVal;
            Val i = coerce(expr(*e.kids[1]));
            if (i == NoVal) return NoVal;
            Val r = inst(Op::Load, Ty::I64, v, i);
            f.blocks[cur].insts.back().ex = &e;
            return r;
        }
        case EK::Call: {
            if (e.a == "len" && e.kids.size() == 1 && e.kids[0]->k == EK::Var &&
                vecs.count(e.kids[0]->a))
                return inst(Op::Len, Ty::I64, vec_of(*e.kids[0]));
            std::vector<Val> args;
            for (const auto &k : e.kids) {
                Val a = coerce(expr(*k));
                if (a == NoVal) return NoVal;
                args.push_back(a);
            }
            Val r = inst(Op::Call, Ty::I64);
            Inst &in = f.blocks[cur].insts.back();
            in.sym = e.a;
            in.args = std::move(args);
            return r;
        }
        default:
            break;
        }
        bad = true;
        return NoVal;
    }

    void cond(const Expr &e, Blk t, Blk fl) {
        if (bad) return;
        if (e.k == EK::Move) return cond(*e.kids[0], t, fl);
        if (e.k == EK::Un && e.a == "!") return cond(*e.kids[0], fl, t);
        if (e.k == EK::Bin && (e.a == "&&" || e.a == "||")) {
            const Blk mid = new_blk();
            if (e.a == "&&") cond(*e.kids[0], mid, fl);
            else cond(*e.kids[0], t, mid);
            if (bad) return;
            seal(mid);
            cur = mid;
            return cond(*e.kids[1], t, fl);
        }
        Val c = truthy(expr(e));
        if (c == NoVal) return;
        br(c, t, fl);
    }

    void step_loop(Blk header, Val k) {
        Val k1 = inst(Op::Add, Ty::I64, k, konst(1));
        jmp(header, {k1});
    }

    bool counted(const Stmt &s, Val lo, Val hi, Val vec) {
        const Blk header = new_blk(), body = new_blk(), step = new_blk(), exit = new_blk();
        jmp(header, {lo});
        const Val k = new_param(header, Ty::I64, "k");
        cur = header;
        br(inst(Op::Lt, Ty::Bool, k, hi), body, exit);
        seal(body);
        cur = body;
        write(s.a, vec == NoVal ? k : inst(Op::Load, Ty::I64, vec, k));
        loops.push_back({step, exit});
        const bool ft = stmts(s.body);
        loops.pop_back();
        if (ft) jmp(step);
        seal(step);
        if (!preds[step].empty()) {
            cur = step;
            step_loop(header, k);
        }
        seal(header);
        seal(exit);
        cur = exit;
        return true;
    }

    bool stmts(const std::vector<StmtP> &body) {
        for (const auto &sp : body)
            if (!stmt(*sp)) return false;
        return !bad;
    }

    bool block_of(const Stmt *s) {
        if (!s) return true;
        if (s->k == SK::Block) return stmts(s->body);
        return stmt(*s);
    }

    bool stmt(const Stmt &s) {
        if (bad) return false;
        line = s.line;
        switch (s.k) {
        case SK::Let:
        case SK::LetTmp:
        case SK::Set: {
            if (s.k == SK::Set && s.a.find('.') != std::string::npos) break;
            write(s.a, expr(*s.e1));
            return !bad;
        }
        case SK::SetIdx: {
            Val v = vec_of(*s.e1);
            Val i = coerce(expr(*s.e2));
            Val x = coerce(expr(*s.e3));
            if (v == NoVal || i == NoVal || x == NoVal) break;
            Inst in;
            in.op = Op::Store;
            in.a = v;
            in.b = i;
            in.c = x;
            in.st = &s;
            in.line = line;
            f.blocks[cur].insts.push_back(std::move(in));
            return true;
        }
        case SK::Return: {
            Val v = coerce(expr(*s.e1));
            if (v == NoVal) break;
            ret(v);
            return false;
        }
        case SK::Expr: {
            if (s.e1->k == EK::Call && s.e1->a == "print") {
                Inst in;
                in.op = Op::Print;
                for (const auto &a : s.e1->kids) {
                    if (a->k == EK::Str || (a->k == EK::Num && a->is_float)) continue;
                    Val v = coerce(expr(*a));
                    if (v == NoVal) return false;
                    in.args.push_back(v);
                }
                in.line = line;
                f.blocks[cur].insts.push_back(std::move(in));
                return true;
            }
            expr(*s.e1);
            return !bad;
        }
        case SK::If: {
            const Stmt *els = s.els && (s.els->k != SK::Block || !s.els->body.empty())
                                  ? s.els.get() : nullptr;
            const Blk tb = new_blk(), join = new_blk(), eb = els ? new_blk() : join;
            cond(*s.e1, tb, eb);
            if (bad) return false;
            seal(tb);
            if (els) seal(eb);
            cur = tb;
            if (stmts(s.body)) jmp(join);
            if (els) {
                cur = eb;
                if (block_of(els)) jmp(join);
            }
            if (bad) return false;
            seal(join);
            if (preds[join].empty()) return false;
            cur = join;
            return true;
        }
        case SK::While: {
            const Blk header = new_blk(), body = new_blk(), exit = new_blk();
            jmp(header);
            cur = header;
            cond(*s.e1, body, exit);
            if (bad) return false;
            seal(body);
            cur = body;
            loops.push_back({header, exit});
            const bool ft = stmts(s.body);
            loops.pop_back();
            if (ft) jmp(header);
            seal(header);
            seal(exit);
            cur = exit;
            return !bad;
        }
        case SK::ForRange: {
            Val lo = coerce(expr(*s.e1));
            Val hi = coerce(expr(*s.e2));
            if (lo == NoVal || hi == NoVal) break;
            return counted(s, lo, hi, NoVal) && !bad;
        }
        case SK::ForIter: {
            Val v = vec_of(*s.e1);
            if (v == NoVal) break;
            Val n = inst(Op::Len, Ty::I64, v);
            return counted(s, konst(0), n, v) && !bad;
        }
        case SK::Break:
        case SK::Continue:
            if (loops.empty()) break;
            jmp(s.k == SK::Break ? loops.back().second : loops.back().first);
            return false;
        default:
            break;
        }
        bad = true;
        return false;
    }

    bool finish(Func &out);
};

bool Lowerer::finish(Func &out) {
    std::vector<char> live(f.blocks.size(), 0);
    std::vector<Blk> stack{0};
    live[0] = 1;
    while (!stack.empty()) {
        Blk b = stack.back();
        stack.pop_back();
        const Term &t = f.blocks[b].term;
        const Edge *es[2] = {t.k != Term::Ret ? &t.t : nullptr, t.k == Term::Br ? &t.f : nullptr};
        for (const Edge *e : es)
            if (e && !live[e->to]) {
                live[e->to] = 1;
                stack.push_back(e->to);
            }
    }
    std::vector<Blk> bmap(f.blocks.size(), NoBlk);
    Blk nb = 0;
    for (size_t b = 0; b < f.blocks.size(); b++)
        if (live[b]) bmap[b] = nb++;
    std::vector<Val> remap(f.ty.size(), NoVal);
    Val nv = 0;
    for (size_t b = 0; b < f.blocks.size(); b++) {
        if (!live[b]) continue;
        for (Val p : f.blocks[b].params)
            if (alias[p] == NoVal) remap[p] = nv++;
        for (const Inst &in : f.blocks[b].insts)
            if (in.res != NoVal) remap[in.res] = nv++;
    }
    bool ok = true;
    auto fix = [&](Val v) {
        if (v == NoVal) return v;
        Val r = remap[resolve(v)];
        if (r == NoVal) ok = false;
        return r;
    };
    auto fix_edge = [&](Edge &e) {
        const std::vector<Val> &ps = f.blocks[e.to].params;
        if (e.args.size() != ps.size()) ok = false;
        std::vector<Val> kept;
        for (size_t i = 0; i < ps.size() && i < e.args.size(); i++) {
            if (alias[ps[i]] != NoVal) continue;
            if (e.args[i] == NoVal) ok = false;
            kept.push_back(fix(e.args[i]));
        }
        e.args = std::move(kept);
        e.to = bmap[e.to];
    };
    Func res;
    res.name = std::move(out.name);
    res.ty.assign(nv, Ty::I64);
    res.label.assign(nv, std::string());
    auto def = [&](Val v) {
        res.ty[remap[v]] = f.ty[v];
        res.label[remap[v]] = f.label[v];
        return remap[v];
    };
    for (size_t b = 0; b < f.blocks.size(); b++) {
        if (!live[b]) continue;
        Block nb2;
        for (Val p : f.blocks[b].params)
            if (alias[p] == NoVal) nb2.params.push_back(def(p));
        for (Inst &in : f.blocks[b].insts) {
            in.a = fix(in.a);
            in.b = fix(in.b);
            in.c = fix(in.c);
            for (Val &x : in.args) x = fix(x);
            if (in.res != NoVal) in.res = def(in.res);
            nb2.insts.push_back(std::move(in));
        }
        Term t = std::move(f.blocks[b].term);
        t.val = fix(t.val);
        if (t.k != Term::Ret) fix_edge(t.t);
        if (t.k == Term::Br) fix_edge(t.f);
        nb2.term = std::move(t);
        res.blocks.push_back(std::move(nb2));
    }
    out = std::move(res);
    return ok;
}
}

bool lower(const std::string &name, const std::vector<Param> &params,
           const std::set<std::string> &vec_params, const std::vector<StmtP> &body, Func &out) {
    out = Func{};
    out.name = name;
    Lowerer L(out);
    L.cur = L.new_blk();
    L.sealed[0] = 1;
    for (const auto &p : params) {
        if (vec_params.count(p.name)) {
            L.vecs[p.name] = L.new_param(0, Ty::Vec, p.name);
        } else {
            L.write(p.name, L.new_param(0, Ty::I64, p.name));
        }
    }
    if (L.stmts(body) && !L.bad) L.ret(L.konst(0));
    if (L.bad) return false;
    return L.finish(out);
}

std::vector<std::vector<Blk>> preds(const Func &f) {
    std::vector<std::vector<Blk>> p(f.blocks.size());
    for (size_t b = 0; b < f.blocks.size(); b++) {
        const Term &t = f.blocks[b].term;
        if (t.k != Term::Ret) p[t.t.to].push_back(static_cast<Blk>(b));
        if (t.k == Term::Br) p[t.f.to].push_back(static_cast<Blk>(b));
    }
    return p;
}

std::vector<Blk> rpo(const Func &f) {
    std::vector<Blk> order;
    std::vector<char> seen(f.blocks.size(), 0);
    std::vector<std::pair<Blk, int>> stack{{0, 0}};
    seen[0] = 1;
    while (!stack.empty()) {
        auto &[b, i] = stack.back();
        const Term &t = f.blocks[b].term;
        const int n = t.k == Term::Br ? 2 : t.k == Term::Jmp ? 1 : 0;
        if (i < n) {
            const Blk s = (i++ == 0 ? t.t : t.f).to;
            if (!seen[s]) {
                seen[s] = 1;
                stack.push_back({s, 0});
            }
        } else {
            order.push_back(b);
            stack.pop_back();
        }
    }
    std::reverse(order.begin(), order.end());
    return order;
}

namespace {
std::string typed(const Func &f, Val v, Ty want, const char *what) {
    if (v == NoVal || v >= f.ty.size()) return std::string(what) + ": missing operand";
    return f.ty[v] == want ? std::string() : std::string(what) + ": operand type mismatch";
}
}

std::string verify(const Func &f) {
    if (f.blocks.empty()) return "no blocks";
    const std::vector<Blk> order = rpo(f);
    if (order.size() != f.blocks.size()) return "unreachable block";
    const std::vector<std::vector<Blk>> pr = preds(f);
    if (!pr[0].empty()) return "entry has predecessors";
    std::vector<uint32_t> num(f.blocks.size());
    for (size_t i = 0; i < order.size(); i++) num[order[i]] = static_cast<uint32_t>(i);
    std::vector<Blk> idom(f.blocks.size(), NoBlk);
    idom[0] = 0;
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 1; i < order.size(); i++) {
            const Blk b = order[i];
            Blk d = NoBlk;
            for (Blk p : pr[b]) {
                if (idom[p] == NoBlk) continue;
                if (d == NoBlk) { d = p; continue; }
                Blk x = p, y = d;
                while (x != y) {
                    while (num[x] > num[y]) x = idom[x];
                    while (num[y] > num[x]) y = idom[y];
                }
                d = x;
            }
            if (d != idom[b]) {
                idom[b] = d;
                changed = true;
            }
        }
    }
    auto dominates = [&](Blk a, Blk b) {
        while (b != a && b != 0) b = idom[b];
        return a == b;
    };
    std::vector<Blk> def_blk(f.ty.size(), NoBlk);
    std::vector<uint32_t> def_pos(f.ty.size(), 0);
    auto define = [&](Val v, Blk b, uint32_t pos) -> bool {
        if (v >= f.ty.size() || def_blk[v] != NoBlk) return false;
        def_blk[v] = b;
        def_pos[v] = pos;
        return true;
    };
    for (Blk b = 0; b < f.blocks.size(); b++) {
        for (Val p : f.blocks[b].params)
            if (!define(p, b, 0)) return "value defined twice";
        for (size_t i = 0; i < f.blocks[b].insts.size(); i++) {
            const Inst &in = f.blocks[b].insts[i];
            const bool has_res = in.op != Op::Store && in.op != Op::Print;
            if (has_res != (in.res != NoVal)) return "instruction result mismatch";
            if (has_res && !define(in.res, b, static_cast<uint32_t>(i + 1))) return "value defined twice";
        }
    }
    auto visible = [&](Val v, Blk b, uint32_t pos) {
        if (v >= f.ty.size() || def_blk[v] == NoBlk) return false;
        return def_blk[v] == b ? def_pos[v] < pos : dominates(def_blk[v], b);
    };
    auto edge_ok = [&](const Edge &e, Blk b, uint32_t end) -> std::string {
        if (e.to >= f.blocks.size()) return "edge to missing block";
        const std::vector<Val> &ps = f.blocks[e.to].params;
        if (e.args.size() != ps.size()) return "edge argument count differs from target parameters";
        for (size_t i = 0; i < ps.size(); i++) {
            if (!visible(e.args[i], b, end)) return "edge argument not defined here";
            if (f.ty[e.args[i]] != f.ty[ps[i]]) return "edge argument type differs from parameter";
        }
        return {};
    };
    for (Blk b = 0; b < f.blocks.size(); b++) {
        const Block &bl = f.blocks[b];
        for (size_t i = 0; i < bl.insts.size(); i++) {
            const Inst &in = bl.insts[i];
            const uint32_t pos = static_cast<uint32_t>(i + 1);
            for (Val v : {in.a, in.b, in.c})
                if (v != NoVal && !visible(v, b, pos)) return "operand not defined here";
            for (Val v : in.args)
                if (!visible(v, b, pos)) return "operand not defined here";
            std::string err;
            switch (in.op) {
            case Op::Const:
                if (in.ty == Ty::Vec || (in.ty == Ty::Bool && in.imm != 0 && in.imm != 1))
                    err = "bad constant";
                break;
            case Op::Undef:
                break;
            case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Mod:
            case Op::BitAnd: case Op::BitOr: case Op::BitXor: case Op::Shl: case Op::Shr:
                err = typed(f, in.a, Ty::I64, "binary");
                if (err.empty()) err = typed(f, in.b, Ty::I64, "binary");
                if (err.empty() && in.ty != Ty::I64) err = "binary: result type";
                break;
            case Op::Neg: case Op::BitNot:
                err = typed(f, in.a, Ty::I64, "unary");
                if (err.empty() && in.ty != Ty::I64) err = "unary: result type";
                break;
            case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
                err = typed(f, in.a, Ty::I64, "compare");
                if (err.empty()) err = typed(f, in.b, Ty::I64, "compare");
                if (err.empty() && in.ty != Ty::Bool) err = "compare: result type";
                break;
            case Op::Not:
                err = typed(f, in.a, Ty::Bool, "not");
                if (err.empty() && in.ty != Ty::Bool) err = "not: result type";
                break;
            case Op::Zext:
                err = typed(f, in.a, Ty::Bool, "zext");
                if (err.empty() && in.ty != Ty::I64) err = "zext: result type";
                break;
            case Op::Len:
                err = typed(f, in.a, Ty::Vec, "len");
                if (err.empty() && in.ty != Ty::I64) err = "len: result type";
                break;
            case Op::Load:
                err = typed(f, in.a, Ty::Vec, "load");
                if (err.empty()) err = typed(f, in.b, Ty::I64, "load");
                if (err.empty() && in.ty != Ty::I64) err = "load: result type";
                break;
            case Op::Store:
                err = typed(f, in.a, Ty::Vec, "store");
                if (err.empty()) err = typed(f, in.b, Ty::I64, "store");
                if (err.empty()) err = typed(f, in.c, Ty::I64, "store");
                break;
            case Op::Call: case Op::Print:
                for (Val v : in.args)
                    if (f.ty[v] != Ty::I64) err = "call: operand type mismatch";
                if (err.empty() && in.op == Op::Call && in.ty != Ty::I64) err = "call: result type";
                break;
            }
            if (!err.empty()) return err;
        }
        const Term &t = bl.term;
        const uint32_t end = static_cast<uint32_t>(bl.insts.size() + 1);
        std::string err;
        switch (t.k) {
        case Term::None:
            return "block without terminator";
        case Term::Jmp:
            err = edge_ok(t.t, b, end);
            break;
        case Term::Br:
            if (!visible(t.val, b, end)) return "branch condition not defined here";
            if (f.ty[t.val] != Ty::Bool) return "branch condition is not a bool";
            err = edge_ok(t.t, b, end);
            if (err.empty()) err = edge_ok(t.f, b, end);
            break;
        case Term::Ret:
            if (!visible(t.val, b, end)) return "return value not defined here";
            if (f.ty[t.val] != Ty::I64) return "return value is not an i64";
            break;
        }
        if (!err.empty()) return err;
    }
    for (Val p : f.blocks[0].params)
        if (f.ty[p] == Ty::Bool) return "bool function parameter";
    return {};
}
}
