#include "ir.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "domain.h"
#include "ssa.h"

namespace ir {
namespace {
using namespace dom;

std::string vname(const ssa::Func &f, ssa::Val v) {
    return "%" + (f.label[v].empty() ? std::string("t") : f.label[v]) + "." + std::to_string(v);
}

struct Engine {
    struct Lin {
        int node;
        __int128 off;
    };

    const ssa::Func &f;
    const std::map<std::string, FnSummary> &sums;
    const bool rel;
    Result &out;

    std::vector<ssa::Blk> order;
    std::vector<uint32_t> num;
    std::vector<std::vector<ssa::Blk>> pred;
    std::vector<char> header;
    std::vector<const ssa::Inst *> def;
    std::vector<int> node;
    std::vector<ssa::Val> tracked;
    std::map<ssa::Val, int> len_node;
    int nodes = 0;
    std::vector<State> in;
    bool saw_ret = false;
    AV ret = bot_av();

    Engine(const ssa::Func &fn, const std::map<std::string, FnSummary> &s, bool r, Result &o)
        : f(fn), sums(s), rel(r), out(o) {}

    bool setup();
    void assign_nodes();
    std::optional<int64_t> konst(ssa::Val v) const {
        if (!def[v] || def[v]->op != ssa::Op::Const) return std::nullopt;
        return def[v]->imm;
    }
    std::optional<Lin> term(ssa::Val v) const;
    void exec(State &s, const ssa::Inst &in);
    bool refine(State &s, ssa::Val c, bool pol);
    bool refine_cmp(State &s, ssa::Op op, bool pol, ssa::Val a, ssa::Val b);
    void sync(State &s);
    bool flow(const State &s, const ssa::Term &t, bool on_true, State &o);
    bool merge(State &dst, const State &src, bool widen);
    bool solve();
    void report();
    void check_div(State &s, const ssa::Inst &in);
    void check_access(State &s, const ssa::Inst &in);
    std::string why(ssa::Val v) const;
};

bool Engine::setup() {
    order = ssa::rpo(f);
    pred = ssa::preds(f);
    num.assign(f.blocks.size(), 0);
    for (size_t i = 0; i < order.size(); i++) num[order[i]] = static_cast<uint32_t>(i);
    header.assign(f.blocks.size(), 0);
    for (size_t b = 0; b < f.blocks.size(); b++)
        for (ssa::Blk p : pred[b])
            if (num[p] >= num[b]) header[b] = 1;
    def.assign(f.ty.size(), nullptr);
    for (const auto &bl : f.blocks)
        for (const auto &in : bl.insts)
            if (in.res != ssa::NoVal) def[in.res] = &in;
    if (f.blocks.size() * f.ty.size() > (1u << 22)) return false;
    node.assign(f.ty.size(), -1);
    if (rel) assign_nodes();
    return true;
}

void Engine::assign_nodes() {
    using ssa::Op;
    auto give = [&](ssa::Val v) {
        if (node[v] >= 0 || nodes >= MAX_NODES || f.ty[v] != ssa::Ty::I64) return;
        node[v] = ++nodes;
        tracked.push_back(v);
    };
    for (ssa::Val p : f.blocks[0].params)
        if (f.ty[p] == ssa::Ty::Vec && nodes < MAX_NODES) len_node[p] = ++nodes;
    for (const auto &bl : f.blocks)
        for (const auto &in : bl.insts)
            if (in.op == Op::Len) {
                node[in.res] = len_node.count(in.a) ? len_node[in.a] : -1;
                if (node[in.res] > 0) tracked.push_back(in.res);
            }
    for (const auto &bl : f.blocks)
        for (ssa::Val p : bl.params) give(p);
    auto const_operand = [&](const ssa::Inst &in) {
        return konst(in.a).has_value() || konst(in.b).has_value();
    };
    for (int pass = 0; pass < 2; pass++)
        for (const auto &bl : f.blocks)
            for (const auto &in : bl.insts) {
                if (in.res == ssa::NoVal) continue;
                switch (in.op) {
                case Op::Const: case Op::Undef: case Op::Load: case Op::Len: continue;
                default: break;
                }
                const bool near = (in.op == Op::Add || in.op == Op::Sub) && const_operand(in);
                if (near == (pass == 0)) give(in.res);
            }
}

std::optional<Engine::Lin> Engine::term(ssa::Val v) const {
    if (const auto c = konst(v)) return Lin{0, *c};
    if (node[v] <= 0) return std::nullopt;
    return Lin{node[v], 0};
}

void Engine::exec(State &s, const ssa::Inst &in) {
    using ssa::Op;
    if (in.op == Op::Store || in.op == Op::Print) return;
    auto &av = s.av;
    AV r = top_av();
    bool wrapped = false;
    switch (in.op) {
    case Op::Const:
        r = const_av(in.imm);
        break;
    case Op::Add: case Op::Sub: case Op::Mul: {
        const AV &a = av[in.a], &b = av[in.b];
        IV iv = in.op == Op::Add ? add_iv(a.iv, b.iv)
              : in.op == Op::Sub ? sub_iv(a.iv, b.iv) : mul_iv(a.iv, b.iv);
        if (rel && in.op == Op::Sub && node[in.a] > 0 && node[in.b] > 0)
            iv = meet_iv(iv, s.z.diff_iv(node[in.a], node[in.b]));
        wrapped = iv.top;
        r.iv = iv;
        if (rel)
            r.cg = in.op == Op::Add ? add_cong(a.cg, b.cg, wrapped)
                 : in.op == Op::Sub ? sub_cong(a.cg, b.cg, wrapped) : mul_cong(a.cg, b.cg, wrapped);
        break;
    }
    case Op::Neg:
        r.iv = neg_iv(av[in.a].iv);
        if (rel) r.cg = neg_cong(av[in.a].cg, r.iv.top);
        break;
    case Op::BitNot:
        r.iv = bitnot_iv(av[in.a].iv);
        if (rel) r.cg = bitnot_cong(av[in.a].cg);
        break;
    case Op::BitAnd: case Op::BitOr: case Op::BitXor: case Op::Shl: case Op::Shr: {
        const std::string_view op = ssa::symbol(in.op);
        const AV &a = av[in.a], &b = av[in.b];
        r.iv = bitwise_iv(op, a.iv, b.iv);
        if (rel) r.cg = bitwise_cong(op, a.cg, b.cg, a.iv, b.iv);
        break;
    }
    case Op::Div: case Op::Mod:
        r = div_facts(in.op == Op::Div, av[in.a], av[in.b], rel).res;
        break;
    case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge: case Op::Not:
        r.iv = rng(0, 1);
        break;
    case Op::Zext:
        r = av[in.a];
        break;
    case Op::Len:
        r.iv = rng(0, INT64_MAX);
        break;
    case Op::Call: {
        auto it = sums.find(in.sym);
        if (rel && it != sums.end() && it->second.valid) {
            const FnSummary &fs = it->second;
            r.iv = fs.top ? unknown_iv() : rng(fs.lo, fs.hi);
            r.cg = Cong{false, fs.mod, fs.rem};
        }
        break;
    }
    default:
        break;
    }
    if (!rel) r.cg = top_cong();
    reduce_iv_cong(r.iv, r.cg);
    const int u = node[in.res];
    if (rel && u > 0) {
        if (in.op == Op::Len) {
            r.iv = meet_iv(r.iv, s.z.iv_of(u));
        } else {
            s.z.forget(u);
            s.z.set_iv(u, r.iv);
            if (!wrapped && (in.op == Op::Add || in.op == Op::Sub)) {
                ssa::Val x = ssa::NoVal;
                __int128 d = 0;
                if (const auto c = konst(in.b)) {
                    x = in.a;
                    d = in.op == Op::Add ? *c : -static_cast<__int128>(*c);
                } else if (const auto k = konst(in.a); k && in.op == Op::Add) {
                    x = in.b;
                    d = *k;
                }
                if (x != ssa::NoVal && node[x] > 0) {
                    s.z.add(u, node[x], d);
                    s.z.add(node[x], u, -d);
                }
            }
        }
    }
    av[in.res] = r;
    if (is_bot(r) || s.z.dead) s.reach = false;
}

void Engine::sync(State &s) {
    if (!rel) return;
    s.z.close();
    if (s.z.dead) {
        s.reach = false;
        return;
    }
    for (ssa::Val v : tracked) {
        AV &a = s.av[v];
        if (is_bot(a)) continue;
        const IV iv = meet_iv(a.iv, s.z.iv_of(node[v]));
        if (iv == a.iv) continue;
        a.iv = iv;
        reduce_iv_cong(a.iv, a.cg);
        if (is_bot(a)) {
            s.reach = false;
            return;
        }
        s.z.set_iv(node[v], a.iv);
    }
}

bool Engine::refine_cmp(State &s, ssa::Op op, bool pol, ssa::Val a, ssa::Val b) {
    using ssa::Op;
    if (!pol) {
        switch (op) {
        case Op::Lt: op = Op::Ge; break;
        case Op::Le: op = Op::Gt; break;
        case Op::Gt: op = Op::Le; break;
        case Op::Ge: op = Op::Lt; break;
        case Op::Eq: op = Op::Ne; break;
        default: op = Op::Eq; break;
        }
    }
    if (op == Op::Gt) { std::swap(a, b); op = Op::Lt; }
    if (op == Op::Ge) { std::swap(a, b); op = Op::Le; }
    AV &A = s.av[a], &B = s.av[b];
    if (op == Op::Lt || op == Op::Le) {
        const int k = op == Op::Lt ? 1 : 0;
        if (!cap_hi(A.iv, hi_of(B.iv) - k) || !cap_lo(B.iv, lo_of(A.iv) + k)) return false;
    } else if (op == Op::Eq) {
        A.iv = B.iv = meet_iv(A.iv, B.iv);
        if (is_empty(A.iv)) return false;
        if (rel) A.cg = B.cg = meet_cong(A.cg, B.cg);
    } else {
        for (AV *x : {&A, &B}) {
            const AV &y = x == &A ? B : A;
            if (x->iv.top || y.iv.top || y.iv.lo != y.iv.hi) continue;
            if (x->iv.lo == y.iv.lo) x->iv.lo++;
            if (x->iv.hi == y.iv.lo && x->iv.lo <= x->iv.hi) x->iv.hi--;
            if (is_empty(x->iv)) return false;
        }
    }
    if (rel && (op == Op::Eq || op == Op::Ne)) {
        for (int side = 0; side < 2; side++) {
            const ssa::Val k = side ? b : a, m = side ? a : b;
            const ssa::Inst *d = def[m];
            if (!d || d->op != Op::Mod) continue;
            const auto mod = konst(d->b), r = konst(k);
            if (!mod || !r || *mod < 2) continue;
            Cong &cg = s.av[d->a].cg;
            if (op == Op::Eq && *r >= 0 && *r < *mod)
                cg = meet_cong(cg, Cong{false, static_cast<uint64_t>(*mod), static_cast<uint64_t>(*r)});
            else if (op == Op::Ne && *mod == 2 && *r == 0)
                cg = meet_cong(cg, Cong{false, 2, 1});
        }
    }
    for (ssa::Val v : {a, b}) {
        reduce_iv_cong(s.av[v].iv, s.av[v].cg);
        if (is_bot(s.av[v])) return false;
        if (rel) s.z.set_iv(node[v], s.av[v].iv);
    }
    const auto ta = term(a), tb = term(b);
    if (rel && ta && tb) {
        const __int128 d = tb->off - ta->off - (op == Op::Lt ? 1 : 0);
        if (op == Op::Lt || op == Op::Le) {
            s.z.add(ta->node, tb->node, d);
        } else if (op == Op::Eq) {
            s.z.add(ta->node, tb->node, d);
            s.z.add(tb->node, ta->node, -d);
        }
    }
    sync(s);
    return s.reach && !s.z.dead;
}

bool Engine::refine(State &s, ssa::Val c, bool pol) {
    using ssa::Op;
    AV &cv = s.av[c];
    if (cv.iv.lo == cv.iv.hi && !cv.iv.top && (cv.iv.lo != 0) != pol) return false;
    const ssa::Inst *d = def[c];
    if (!d) return true;
    switch (d->op) {
    case Op::Not: return refine(s, d->a, !pol);
    case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
        return refine_cmp(s, d->op, pol, d->a, d->b);
    default: return true;
    }
}

bool Engine::flow(const State &s, const ssa::Term &t, bool on_true, State &o) {
    o = s;
    if (t.k == ssa::Term::Br && !refine(o, t.val, on_true)) return false;
    const ssa::Edge &e = on_true || t.k == ssa::Term::Jmp ? t.t : t.f;
    const std::vector<ssa::Val> &ps = f.blocks[e.to].params;
    std::vector<AV> snap(ps.size());
    for (size_t i = 0; i < ps.size(); i++) snap[i] = o.av[e.args[i]];
    if (rel)
        for (ssa::Val p : ps) o.z.forget(node[p]);
    for (size_t i = 0; i < ps.size(); i++) {
        const ssa::Val p = ps[i], a = e.args[i];
        o.av[p] = snap[i];
        if (!rel || node[p] <= 0) continue;
        o.z.set_iv(node[p], snap[i].iv);
        if (node[a] > 0 && std::find(ps.begin(), ps.end(), a) == ps.end()) {
            o.z.add(node[p], node[a], 0);
            o.z.add(node[a], node[p], 0);
        }
    }
    sync(o);
    return o.reach;
}

bool Engine::merge(State &dst, const State &src, bool widen) {
    if (!dst.reach) {
        dst = src;
        return true;
    }
    State nw = dst;
    for (size_t v = 0; v < nw.av.size(); v++) {
        AV j = join_av(dst.av[v], src.av[v]);
        if (widen) j.iv = widen_iv(dst.av[v].iv, j.iv);
        nw.av[v] = j;
    }
    if (rel) {
        Zone j = Zone::join(dst.z, src.z);
        if (widen) nw.z = Zone::widen(dst.z, std::move(j));
        else nw.z = std::move(j);
    }
    if (nw == dst) return false;
    dst = std::move(nw);
    return true;
}

bool Engine::solve() {
    using ssa::Term;
    in.assign(f.blocks.size(), State{});
    State entry;
    entry.reach = true;
    entry.av.assign(f.ty.size(), bot_av());
    entry.z = Zone(rel ? nodes : 0);
    for (ssa::Val p : f.blocks[0].params) entry.av[p] = top_av();
    for (const auto &[v, n] : len_node) entry.z.add(0, n, 0);
    in[0] = std::move(entry);
    std::set<uint32_t> work{0};
    size_t budget = 64 * f.blocks.size() + 1024;
    while (!work.empty()) {
        if (budget-- == 0) return false;
        const ssa::Blk b = order[*work.begin()];
        work.erase(work.begin());
        State s = in[b];
        if (!s.reach) continue;
        s.z.close();
        for (const auto &inst : f.blocks[b].insts) {
            exec(s, inst);
            if (!s.reach) break;
        }
        if (!s.reach) continue;
        const Term &t = f.blocks[b].term;
        const int n = t.k == Term::Br ? 2 : t.k == Term::Jmp ? 1 : 0;
        for (int i = 0; i < n; i++) {
            State e;
            if (!flow(s, t, i == 0, e)) continue;
            const ssa::Blk to = (i == 0 ? t.t : t.f).to;
            if (merge(in[to], e, header[to])) work.insert(num[to]);
        }
    }
    return true;
}

std::string Engine::why(ssa::Val v) const {
    const ssa::Inst *d = def[v];
    if (!d) {
        for (ssa::Val p : f.blocks[0].params)
            if (p == v) return "parameter `" + f.label[v] + "`";
        return "merged or loop-carried value of `" + f.label[v] + "`";
    }
    using ssa::Op;
    const std::string at = " at line " + std::to_string(d->line);
    switch (d->op) {
    case Op::Const: return "literal " + std::to_string(d->imm);
    case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Mod:
    case Op::BitAnd: case Op::BitOr: case Op::BitXor: case Op::Shl: case Op::Shr:
        return "`" + vname(f, d->a) + " " + std::string(ssa::symbol(d->op)) +
               " " + vname(f, d->b) + "`" + at;
    case Op::Len: return "`len(" + f.label[d->a] + ")`, a non-negative vector length";
    case Op::Load: return "element of `" + f.label[d->a] + "`" + at;
    case Op::Call: {
        auto it = sums.find(d->sym);
        return it != sums.end() && it->second.valid ? "summary of `" + d->sym + "()`"
                                                    : "call `" + d->sym + "()`" + at;
    }
    default: return "value computed" + at;
    }
}

void Engine::check_div(State &s, const ssa::Inst &in) {
    if (!in.ex) return;
    const bool is_div = in.op == ssa::Op::Div;
    const DivFacts d = div_facts(is_div, s.av[in.a], s.av[in.b], rel);
    if (!d.safe && !d.nonzero) return;
    Proof p;
    p.fn = f.name;
    p.line = in.line;
    const std::string a = vname(f, in.a), b = vname(f, in.b), op = is_div ? " / " : " % ";
    p.text = "fn " + f.name + ", line " + std::to_string(in.line) +
             (d.safe ? ": check dropped on `" : ": div-by-zero check dropped on `") + a + op + b + "`\n" +
             "  " + a + " in " + dom_text(s.av[in.a]) + ": " + why(in.a) + "\n" +
             "  " + b + " in " + dom_text(s.av[in.b]) + ": " + why(in.b) + "\n" +
             "  " + d.why + ", so `" + (is_div ? "/" : "%") + "` needs no runtime check\n";
    (d.safe ? out.unchecked : out.nonzero_div).insert(in.ex);
    out.proofs.push_back(std::move(p));
}

void Engine::check_access(State &s, const ssa::Inst &in) {
    if (!rel || (!in.ex && !in.st)) return;
    const auto ti = term(in.b);
    const auto len = len_node.find(in.a);
    if (!ti || len == len_node.end()) return;
    const bool lower = nonneg(s.av[in.b].iv) || s.z.le(0, ti->node, ti->off);
    const bool upper = s.z.le(ti->node, len->second, -1 - ti->off);
    if (!lower || !upper) return;
    const std::string v = f.label[in.a], i = vname(f, in.b);
    Proof p;
    p.fn = f.name;
    p.line = in.line;
    p.text = "fn " + f.name + ", line " + std::to_string(in.line) + ": bounds check dropped on `" + v +
             (in.st ? "[...] = ...`\n" : "[...]`\n") + "  index " + i + " in " + dom_text(s.av[in.b]) +
             ": " + why(in.b) + "\n  the zone proves `0 <= " + i + "` and `" + i + " - len(" + v +
             ") <= -1`\n";
    if (in.ex) out.unchecked_idx.insert(in.ex);
    if (in.st) out.unchecked_setidx.insert(in.st);
    out.proofs.push_back(std::move(p));
}

void Engine::report() {
    using ssa::Op;
    for (ssa::Blk b : order) {
        State s = in[b];
        if (!s.reach) continue;
        s.z.close();
        for (const auto &inst : f.blocks[b].insts) {
            if (inst.op == Op::Div || inst.op == Op::Mod) check_div(s, inst);
            if (inst.op == Op::Load || inst.op == Op::Store) check_access(s, inst);
            exec(s, inst);
            if (!s.reach) break;
        }
        const ssa::Term &t = f.blocks[b].term;
        if (!s.reach || t.k != ssa::Term::Ret) continue;
        const AV &v = s.av[t.val];
        ret = saw_ret ? AV{hull_iv(ret.iv, v.iv), join_cong(ret.cg, v.cg)} : v;
        saw_ret = true;
    }
}
}

bool analyze(const std::string &fn, const std::vector<Param> &params,
             const std::set<std::string> &vec_params, const std::vector<StmtP> &body, int level,
             const std::map<std::string, FnSummary> &summaries, Result &out, FnSummary *summary) {
    out = Result{};
    if (summary) *summary = FnSummary{};
    ssa::Func f;
    if (!ssa::lower(fn, params, vec_params, body, f)) return false;
    const std::string bad = ssa::verify(f);
    if (!bad.empty()) {
        std::fprintf(stderr, "brat-cxx: internal: malformed SSA in fn %s (%s); checks kept\n", fn.c_str(),
                     bad.c_str());
        return false;
    }
    Engine e(f, summaries, level >= 2, out);
    if (!e.setup() || !e.solve()) return false;
    e.report();
    if (summary && e.saw_ret && !is_bot(e.ret)) {
        summary->valid = true;
        summary->top = e.ret.iv.top;
        summary->lo = e.ret.iv.lo;
        summary->hi = e.ret.iv.hi;
        summary->mod = e.ret.cg.m;
        summary->rem = e.ret.cg.r;
    }
    return true;
}
}
