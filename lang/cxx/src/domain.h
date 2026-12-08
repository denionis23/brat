#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

namespace ir::dom {
struct IV {
    bool top = true;
    int64_t lo = 0, hi = 0;
    bool operator==(const IV &) const = default;
};

inline IV unknown_iv() { return IV{}; }
inline IV cst(int64_t v) { IV x; x.top = false; x.lo = x.hi = v; return x; }
inline IV rng(int64_t lo, int64_t hi) { IV x; x.top = false; x.lo = lo; x.hi = hi; return x; }
inline bool is_empty(const IV &a) { return !a.top && a.lo > a.hi; }
inline bool nonneg(const IV &a) { return !a.top && a.lo >= 0; }
inline bool positive(const IV &a) { return !a.top && a.lo >= 1; }
inline bool nonpos(const IV &a) { return !a.top && a.hi <= 0; }
inline bool negative(const IV &a) { return !a.top && a.hi <= -1; }

inline std::string iv_text(const IV &a) {
    if (a.top) return "unknown";
    if (a.lo == a.hi) return std::to_string(a.lo);
    return "[" + std::to_string(a.lo) + ", " + std::to_string(a.hi) + "]";
}

inline bool fits(__int128 v) {
    return v >= static_cast<__int128>(INT64_MIN) && v <= static_cast<__int128>(INT64_MAX);
}

inline IV add_iv(const IV &a, const IV &b) {
    if (a.top || b.top) return unknown_iv();
    __int128 l = static_cast<__int128>(a.lo) + b.lo;
    __int128 h = static_cast<__int128>(a.hi) + b.hi;
    if (!fits(l) || !fits(h)) return unknown_iv();
    return rng(static_cast<int64_t>(l), static_cast<int64_t>(h));
}

inline IV sub_iv(const IV &a, const IV &b) {
    if (a.top || b.top) return unknown_iv();
    __int128 l = static_cast<__int128>(a.lo) - b.hi;
    __int128 h = static_cast<__int128>(a.hi) - b.lo;
    if (!fits(l) || !fits(h)) return unknown_iv();
    return rng(static_cast<int64_t>(l), static_cast<int64_t>(h));
}

inline IV mul_iv(const IV &a, const IV &b) {
    if (a.top || b.top) return unknown_iv();
    __int128 p1 = static_cast<__int128>(a.lo) * b.lo;
    __int128 p2 = static_cast<__int128>(a.lo) * b.hi;
    __int128 p3 = static_cast<__int128>(a.hi) * b.lo;
    __int128 p4 = static_cast<__int128>(a.hi) * b.hi;
    __int128 l = std::min(std::min(p1, p2), std::min(p3, p4));
    __int128 h = std::max(std::max(p1, p2), std::max(p3, p4));
    if (!fits(l) || !fits(h)) return unknown_iv();
    return rng(static_cast<int64_t>(l), static_cast<int64_t>(h));
}

inline IV neg_iv(const IV &a) {
    if (a.top || a.lo == INT64_MIN) return unknown_iv();
    return rng(-a.hi, -a.lo);
}

inline int64_t eval_shl64(int64_t a, int64_t b) {
    return static_cast<int64_t>(static_cast<uint64_t>(a) << (static_cast<uint64_t>(b) & 63u));
}

inline int64_t eval_shr64(int64_t a, int64_t b) {
    uint64_t s = static_cast<uint64_t>(b) & 63u;
    if (s == 0) return a;
    uint64_t ua = static_cast<uint64_t>(a);
    return a < 0 ? static_cast<int64_t>((ua >> s) | (~0ULL << (64u - s)))
                 : static_cast<int64_t>(ua >> s);
}

inline int64_t bitmask_ceil64(int64_t x) {
    if (x <= 0) return 0;
    return static_cast<int64_t>(~uint64_t{0} >> std::countl_zero(static_cast<uint64_t>(x)));
}

inline IV bitnot_iv(const IV &a) {
    if (is_empty(a)) return a;
    if (a.top) return unknown_iv();
    return rng(~a.hi, ~a.lo);
}


inline IV bitwise_iv(std::string_view op, const IV &a, const IV &c) {
    if (is_empty(a) || is_empty(c)) return rng(1, 0);
    if (!a.top && a.lo == a.hi && !c.top && c.lo == c.hi) {
        uint64_t ua = static_cast<uint64_t>(a.lo), uc = static_cast<uint64_t>(c.lo);
        if (op == "&") return cst(static_cast<int64_t>(ua & uc));
        if (op == "|") return cst(static_cast<int64_t>(ua | uc));
        if (op == "^") return cst(static_cast<int64_t>(ua ^ uc));
        if (op == "<<") return cst(eval_shl64(a.lo, c.lo));
        if (op == ">>") return cst(eval_shr64(a.lo, c.lo));
    }
    if (op == "&") {
        if (nonneg(c)) return rng(0, nonneg(a) ? std::min(a.hi, c.hi) : c.hi);
        if (nonneg(a)) return rng(0, a.hi);
        if (negative(a) && negative(c)) {
            int64_t worst = std::min(a.lo, c.lo);
            int64_t lo_bound = -bitmask_ceil64(~worst) - 1;
            return rng(lo_bound, std::min(a.hi, c.hi));
        }
        return unknown_iv();
    }
    if (op == "|") {
        if (nonneg(a) && nonneg(c))
            return rng(std::max(a.lo, c.lo), bitmask_ceil64(a.hi | c.hi));
        return unknown_iv();
    }
    if (op == "^") {
        if (nonneg(a) && nonneg(c))
            return rng(0, bitmask_ceil64(a.hi | c.hi));
        return unknown_iv();
    }
    if (op == ">>") {
        if (!c.top && c.lo >= 0 && c.hi <= 63) {
            if (a.top && c.lo == 0) return unknown_iv();
            int64_t alo = a.top ? INT64_MIN : a.lo;
            int64_t ahi = a.top ? INT64_MAX : a.hi;
            if (alo >= 0) return rng(eval_shr64(alo, c.hi), eval_shr64(ahi, c.lo));
            if (ahi < 0) return rng(eval_shr64(alo, c.lo), eval_shr64(ahi, c.hi));
            return rng(eval_shr64(alo, c.lo), eval_shr64(ahi, c.lo));
        }
        return unknown_iv();
    }
    if (op == "<<") {
        if (!a.top && !c.top && c.lo >= 0 && c.hi <= 62) {
            __int128 mlo = static_cast<__int128>(1ULL << c.lo);
            __int128 mhi = static_cast<__int128>(1ULL << c.hi);
            __int128 p1 = static_cast<__int128>(a.lo) * mlo;
            __int128 p2 = static_cast<__int128>(a.lo) * mhi;
            __int128 p3 = static_cast<__int128>(a.hi) * mlo;
            __int128 p4 = static_cast<__int128>(a.hi) * mhi;
            __int128 l = std::min(std::min(p1, p2), std::min(p3, p4));
            __int128 h = std::max(std::max(p1, p2), std::max(p3, p4));
            if (fits(l) && fits(h)) return rng(static_cast<int64_t>(l), static_cast<int64_t>(h));
        }
        return unknown_iv();
    }
    return unknown_iv();
}

inline IV meet_iv(const IV &a, const IV &b) {
    if (a.top) return b;
    if (b.top) return a;
    return rng(std::max(a.lo, b.lo), std::min(a.hi, b.hi));
}

inline IV hull_iv(const IV &a, const IV &b) {
    if (a.top || b.top) return unknown_iv();
    return rng(std::min(a.lo, b.lo), std::max(a.hi, b.hi));
}


inline bool excludes_div_overflow(const IV &a, const IV &b) {
    if (a.top || b.top) return false;
    const bool may_min = a.lo <= INT64_MIN && a.hi >= INT64_MIN;
    const bool may_neg_one = b.lo <= -1 && b.hi >= -1;
    return !may_min || !may_neg_one;
}

inline IV div_iv(const IV &a, const IV &b) { return rng(a.lo / b.hi, a.hi / b.lo); }
inline IV mod_iv(const IV &a, const IV &b) {
    int64_t hi = std::min(a.hi, b.hi - 1);
    return rng(0, hi < 0 ? 0 : hi);
}

struct Cong {
    bool operator==(const Cong &) const = default;
    bool bot = false;
    uint64_t m = 1;
    uint64_t r = 0;
};

inline Cong top_cong() { return Cong{false, 1, 0}; }
inline Cong cst_cong(int64_t v) { return Cong{false, 0, static_cast<uint64_t>(v)}; }

inline uint64_t euclid_mod(__int128 x, uint64_t m) {
    if (m <= 1) return 0;
    __int128 rem = x % static_cast<__int128>(m);
    if (rem < 0) rem += static_cast<__int128>(m);
    return static_cast<uint64_t>(rem);
}

inline Cong norm_cong(uint64_t m, __int128 r) {
    if (m == 0) return Cong{false, 0, static_cast<uint64_t>(static_cast<int64_t>(r))};
    if (m == 1) return top_cong();
    return Cong{false, m, euclid_mod(r, m)};
}

inline Cong wrap_cong(const Cong &c) {
    if (c.bot || c.m <= 1) return c;
    uint64_t pow2 = c.m & (~c.m + 1ULL);
    if (pow2 <= 1) return top_cong();
    return Cong{false, pow2, c.r % pow2};
}

inline std::string cong_text(const Cong &c) {
    if (c.bot) return "empty";
    if (c.m == 0) return "== " + std::to_string(static_cast<int64_t>(c.r));
    if (c.m == 1) return "Z";
    return std::to_string(c.m) + "Z + " + std::to_string(c.r);
}

inline Cong add_cong(const Cong &a, const Cong &b, bool wrapped) {
    if (a.bot || b.bot) return Cong{true, 1, 0};
    if (a.m == 0 && b.m == 0) {
        uint64_t res = a.r + b.r;
        return Cong{false, 0, res};
    }
    uint64_t g = std::gcd(a.m, b.m);
    __int128 ra = (a.m == 0) ? static_cast<__int128>(static_cast<int64_t>(a.r)) : static_cast<__int128>(a.r);
    __int128 rb = (b.m == 0) ? static_cast<__int128>(static_cast<int64_t>(b.r)) : static_cast<__int128>(b.r);
    Cong out = norm_cong(g, ra + rb);
    return wrapped ? wrap_cong(out) : out;
}

inline Cong sub_cong(const Cong &a, const Cong &b, bool wrapped) {
    if (a.bot || b.bot) return Cong{true, 1, 0};
    if (a.m == 0 && b.m == 0) {
        uint64_t res = a.r - b.r;
        return Cong{false, 0, res};
    }
    uint64_t g = std::gcd(a.m, b.m);
    __int128 ra = (a.m == 0) ? static_cast<__int128>(static_cast<int64_t>(a.r)) : static_cast<__int128>(a.r);
    __int128 rb = (b.m == 0) ? static_cast<__int128>(static_cast<int64_t>(b.r)) : static_cast<__int128>(b.r);
    Cong out = norm_cong(g, ra - rb);
    return wrapped ? wrap_cong(out) : out;
}

inline Cong neg_cong(const Cong &a, bool wrapped) {
    return sub_cong(cst_cong(0), a, wrapped);
}

inline Cong bitnot_cong(const Cong &a) {
    if (a.bot) return a;
    if (a.m == 0) return cst_cong(~static_cast<int64_t>(a.r));
    return sub_cong(cst_cong(-1), a, false);
}

inline Cong bitwise_cong(std::string_view op, const Cong &a, const Cong &c,
                  const IV &av, const IV &cv) {
    if (a.bot || c.bot) return Cong{true, 1, 0};
    if (a.m == 0 && c.m == 0) {
        int64_t va = static_cast<int64_t>(a.r), vc = static_cast<int64_t>(c.r);
        if (op == "&") return cst_cong(static_cast<int64_t>(a.r & c.r));
        if (op == "|") return cst_cong(static_cast<int64_t>(a.r | c.r));
        if (op == "^") return cst_cong(static_cast<int64_t>(a.r ^ c.r));
        if (op == "<<") return cst_cong(eval_shl64(va, vc));
        if (op == ">>") return cst_cong(eval_shr64(va, vc));
    }
    if (op == "<<") {
        if (!cv.top && cv.lo >= 1 && cv.hi <= 62) {
            uint64_t sh = 1ULL << cv.lo;
            Cong base = wrap_cong(a);
            if (cv.lo == cv.hi && base.m >= 2) {
                unsigned __int128 m128 = static_cast<unsigned __int128>(base.m) << cv.lo;
                uint64_t nm = m128 > (1ULL << 62) ? (1ULL << 62) : static_cast<uint64_t>(m128);
                uint64_t nr = (base.r << cv.lo) % nm;
                return norm_cong(nm, nr);
            }
            return Cong{false, sh, 0};
        }
        return top_cong();
    }
    if (op == "&") {
        auto mask_cong = [](const Cong &x, uint64_t mask) -> Cong {
            uint64_t lowbit = mask & (~mask + 1ULL);
            Cong out = top_cong();
            if (lowbit >= 2 && lowbit <= (1ULL << 62)) out = Cong{false, lowbit, 0};
            uint64_t m1 = mask + 1ULL;
            if (m1 >= 2 && (m1 & mask) == 0 && m1 <= (1ULL << 62) && x.m != 1) {
                uint64_t g = x.m == 0 ? m1 : std::gcd(x.m, m1);
                if (g >= 2) {
                    uint64_t rx = x.r % g;
                    if (g > out.m) out = Cong{false, g, rx};
                }
            }
            return out;
        };
        if (c.m == 0) return mask_cong(a, c.r);
        if (a.m == 0) return mask_cong(c, a.r);
        return top_cong();
    }
    if (op == "|" || op == "^") {
        auto lowbits_op = [&](const Cong &x, uint64_t k) -> Cong {
            Cong wx = wrap_cong(x);
            if (wx.m >= 2 && (wx.m & (wx.m - 1)) == 0 && k < wx.m) {
                uint64_t nr = (op == "|") ? (wx.r | k) : (wx.r ^ k);
                return Cong{false, wx.m, nr % wx.m};
            }
            if (op == "|" && (k & 1ULL) != 0) return Cong{false, 2, 1};
            return top_cong();
        };
        if (c.m == 0) return lowbits_op(a, c.r);
        if (a.m == 0) return lowbits_op(c, a.r);
        if (op == "|") {
            Cong wa = wrap_cong(a), wc = wrap_cong(c);
            if ((wa.m >= 2 && (wa.r & 1ULL) != 0) || (wc.m >= 2 && (wc.r & 1ULL) != 0))
                return Cong{false, 2, 1};
        }
        return top_cong();
    }
    (void)av;
    return top_cong();
}

inline uint64_t safe_mul_gcd(uint64_t x, uint64_t y) {
    if (x == 0 || y == 0) return 0;
    unsigned __int128 p = static_cast<unsigned __int128>(x) * static_cast<unsigned __int128>(y);
    if (p > (1ULL << 62)) return 1;
    return static_cast<uint64_t>(p);
}

inline Cong mul_cong(const Cong &a, const Cong &b, bool wrapped) {
    if (a.bot || b.bot) return Cong{true, 1, 0};
    if (a.m == 0 && b.m == 0) return Cong{false, 0, a.r * b.r};
    __int128 ra = (a.m == 0) ? static_cast<__int128>(static_cast<int64_t>(a.r)) : static_cast<__int128>(a.r);
    __int128 rb = (b.m == 0) ? static_cast<__int128>(static_cast<int64_t>(b.r)) : static_cast<__int128>(b.r);
    uint64_t ara = static_cast<uint64_t>(ra < 0 ? -ra : ra);
    uint64_t arb = static_cast<uint64_t>(rb < 0 ? -rb : rb);
    uint64_t t1 = safe_mul_gcd(a.m, b.m);
    uint64_t t2 = safe_mul_gcd(a.m, arb);
    uint64_t t3 = safe_mul_gcd(b.m, ara);
    if (t1 == 1 || t2 == 1 || t3 == 1) {
        Cong fb = top_cong();
        return wrapped ? wrap_cong(fb) : fb;
    }
    uint64_t g = std::gcd(t1, std::gcd(t2, t3));
    __int128 prod = ra * rb;
    if (!fits(prod) && !wrapped) return wrap_cong(top_cong());
    Cong out = (g == 0) ? Cong{false, 0, static_cast<uint64_t>(static_cast<int64_t>(prod))}
                        : norm_cong(g, prod);
    return wrapped ? wrap_cong(out) : out;
}

inline Cong join_cong(const Cong &a, const Cong &b) {
    if (a.bot) return b;
    if (b.bot) return a;
    __int128 ra = (a.m == 0) ? static_cast<__int128>(static_cast<int64_t>(a.r))
                             : static_cast<__int128>(a.r);
    __int128 rb = (b.m == 0) ? static_cast<__int128>(static_cast<int64_t>(b.r))
                             : static_cast<__int128>(b.r);
    __int128 diff = ra >= rb ? (ra - rb) : (rb - ra);
    if (diff > static_cast<__int128>(1ULL << 62)) return top_cong();
    uint64_t g = std::gcd(std::gcd(a.m, b.m), static_cast<uint64_t>(diff));
    return norm_cong(g, ra);
}

inline Cong meet_cong(const Cong &a, const Cong &b) {
    if (a.bot || b.bot) return Cong{true, 1, 0};
    if (a.m == 1) return b;
    if (b.m == 1) return a;
    if (a.m == 0) {
        int64_t ca = static_cast<int64_t>(a.r);
        if (b.m == 0) return ca == static_cast<int64_t>(b.r) ? a : Cong{true, 1, 0};
        return euclid_mod(ca, b.m) == b.r ? a : Cong{true, 1, 0};
    }
    if (b.m == 0) return meet_cong(b, a);
    uint64_t g = std::gcd(a.m, b.m);
    if ((a.r % g) != (b.r % g)) return Cong{true, 1, 0};
    unsigned __int128 lcm128 = static_cast<unsigned __int128>(a.m / g) * b.m;
    if (lcm128 > (1ULL << 62)) return a.m >= b.m ? a : b;
    uint64_t lcm = static_cast<uint64_t>(lcm128);
    int64_t m1 = static_cast<int64_t>(a.m / g);
    int64_t m2 = static_cast<int64_t>(b.m / g);
    __int128 old_r = m1, r = m2;
    __int128 old_s = 1, s = 0;
    while (r != 0) {
        __int128 q = old_r / r;
        __int128 tmp_r = old_r - q * r; old_r = r; r = tmp_r;
        __int128 tmp_s = old_s - q * s; old_s = s; s = tmp_s;
    }
    __int128 diff = (static_cast<__int128>(b.r) - static_cast<__int128>(a.r)) / static_cast<__int128>(g);
    uint64_t k = euclid_mod(diff * old_s, static_cast<uint64_t>(m2));
    __int128 combined = static_cast<__int128>(a.r) + static_cast<__int128>(a.m) * static_cast<__int128>(k);
    return norm_cong(lcm, combined);
}

inline void reduce_iv_cong(IV &iv, Cong &cg) {
    if (cg.bot) {
        iv = rng(1, 0);
        return;
    }
    if (is_empty(iv)) {
        cg.bot = true;
        return;
    }
    if (iv.top) {
        if (cg.m == 0) iv = cst(static_cast<int64_t>(cg.r));
        return;
    }
    if (cg.m == 0) {
        iv = meet_iv(iv, cst(static_cast<int64_t>(cg.r)));
        if (is_empty(iv)) cg.bot = true;
        return;
    }
    if (cg.m == 1) {
        if (iv.lo == iv.hi) cg = cst_cong(iv.lo);
        return;
    }
    uint64_t r_lo = euclid_mod(iv.lo, cg.m);
    uint64_t d_lo = (cg.r >= r_lo) ? (cg.r - r_lo) : (cg.m - (r_lo - cg.r));
    __int128 nlo = static_cast<__int128>(iv.lo) + static_cast<__int128>(d_lo);

    uint64_t r_hi = euclid_mod(iv.hi, cg.m);
    uint64_t d_hi = (r_hi >= cg.r) ? (r_hi - cg.r) : (cg.m - (cg.r - r_hi));
    __int128 nhi = static_cast<__int128>(iv.hi) - static_cast<__int128>(d_hi);

    if (nlo > nhi || !fits(nlo) || !fits(nhi)) {
        iv = rng(1, 0);
        cg.bot = true;
        return;
    }
    iv = rng(static_cast<int64_t>(nlo), static_cast<int64_t>(nhi));
    if (iv.lo == iv.hi) cg = cst_cong(iv.lo);
}

inline IV join_iv(const IV &a, const IV &b) {
    if (is_empty(a)) return b;
    if (is_empty(b)) return a;
    return hull_iv(a, b);
}

inline IV widen_iv(const IV &old, const IV &nw) {
    if (is_empty(old)) return nw;
    if (is_empty(nw)) return old;
    if (old.top || nw.top) return unknown_iv();
    const int64_t lo = nw.lo < old.lo ? INT64_MIN : old.lo;
    const int64_t hi = nw.hi > old.hi ? INT64_MAX : old.hi;
    return lo == INT64_MIN && hi == INT64_MAX ? unknown_iv() : rng(lo, hi);
}

struct AV {
    IV iv;
    Cong cg;
    bool operator==(const AV &) const = default;
};

inline AV top_av() { return AV{unknown_iv(), top_cong()}; }
inline AV bot_av() { return AV{rng(1, 0), Cong{true, 1, 0}}; }
inline AV const_av(int64_t c) { return AV{cst(c), cst_cong(c)}; }
inline bool is_bot(const AV &a) { return is_empty(a.iv) || a.cg.bot; }

inline AV join_av(const AV &a, const AV &b) {
    if (is_bot(a)) return b;
    if (is_bot(b)) return a;
    return AV{join_iv(a.iv, b.iv), join_cong(a.cg, b.cg)};
}

constexpr int MAX_NODES = 48;
const __int128 INF = static_cast<__int128>(1) << 110;

struct Zone {
    int n = 1;
    std::vector<__int128> m;
    bool dead = false;
    bool closed = true;

    Zone() : m(1, 0) {}

    explicit Zone(int nodes) : n(nodes + 1), m(static_cast<size_t>(n) * n, INF) {
        for (int i = 0; i < n; ++i) {
            at(i, i) = 0;
            if (i) reset_range(i);
        }
    }

    __int128 &at(int i, int j) { return m[static_cast<size_t>(i) * n + j]; }
    __int128 at(int i, int j) const { return m[static_cast<size_t>(i) * n + j]; }

    void reset_range(int u) {
        at(u, 0) = INT64_MAX;
        at(0, u) = -static_cast<__int128>(INT64_MIN);
    }

    void forget(int u) {
        if (u <= 0) return;
        for (int k = 0; k < n; ++k) at(u, k) = at(k, u) = INF;
        at(u, u) = 0;
        reset_range(u);
    }

    void close() {
        if (closed || dead) return;
        for (int k = 0; k < n; ++k)
            for (int i = 0; i < n; ++i) {
                if (at(i, k) >= INF) continue;
                for (int j = 0; j < n; ++j) {
                    if (at(k, j) >= INF) continue;
                    const __int128 c = at(i, k) + at(k, j);
                    if (c < at(i, j)) at(i, j) = c;
                }
            }
        for (int i = 0; i < n; ++i)
            if (at(i, i) < 0) dead = true;
        closed = true;
    }

    void add(int u, int w, __int128 c) {
        if (dead || u < 0 || w < 0) return;
        if (u == w) {
            if (c < 0) dead = true;
            return;
        }
        if (c >= at(u, w)) return;
        close();
        if (dead) return;
        at(u, w) = c;
        for (int i = 0; i < n; ++i) {
            if (at(i, u) >= INF) continue;
            for (int j = 0; j < n; ++j) {
                if (at(w, j) >= INF) continue;
                const __int128 v = at(i, u) + c + at(w, j);
                if (v < at(i, j)) at(i, j) = v;
            }
        }
        for (int i = 0; i < n; ++i)
            if (at(i, i) < 0) dead = true;
    }

    void set_iv(int u, const IV &iv) {
        if (u <= 0 || iv.top) return;
        if (is_empty(iv)) {
            dead = true;
            return;
        }
        add(u, 0, iv.hi);
        add(0, u, -static_cast<__int128>(iv.lo));
    }

    bool le(int u, int w, __int128 c) {
        if (dead) return true;
        close();
        return dead || at(u, w) <= c;
    }

    IV iv_of(int u) {
        close();
        if (u <= 0 || dead) return unknown_iv();
        const __int128 lo = -at(0, u), hi = at(u, 0);
        return fits(lo) && fits(hi) ? rng(static_cast<int64_t>(lo), static_cast<int64_t>(hi))
                                    : unknown_iv();
    }

    IV diff_iv(int u, int w) {
        close();
        if (dead || at(u, w) >= INF || at(w, u) >= INF) return unknown_iv();
        const __int128 lo = -at(w, u), hi = at(u, w);
        return fits(lo) && fits(hi) ? rng(static_cast<int64_t>(lo), static_cast<int64_t>(hi))
                                    : unknown_iv();
    }

    static Zone join(Zone a, Zone b) {
        if (a.dead) return b;
        if (b.dead) return a;
        a.close();
        b.close();
        for (size_t i = 0; i < a.m.size(); ++i) a.m[i] = std::max(a.m[i], b.m[i]);
        return a;
    }

    static Zone widen(const Zone &old, Zone nw) {
        if (old.dead) return nw;
        if (nw.dead) return old;
        nw.close();
        Zone r = old;
        for (size_t i = 0; i < r.m.size(); ++i)
            if (nw.m[i] > old.m[i]) r.m[i] = INF;
        r.closed = false;
        return r;
    }
};

struct State {
    bool reach = false;
    std::vector<AV> av;
    Zone z;
    bool operator==(const State &o) const {
        return reach == o.reach && av == o.av && z.dead == o.z.dead && z.m == o.z.m;
    }
};

struct DivFacts {
    bool safe = false;
    bool nonzero = false;
    AV res = top_av();
    const char *why = "";
};

inline DivFacts div_facts(bool is_div, const AV &a, const AV &b, bool rel) {
    DivFacts d;
    const bool pos_ops = nonneg(a.iv) && positive(b.iv);
    const bool neg_ops = nonpos(a.iv) && negative(b.iv) && excludes_div_overflow(a.iv, b.iv);
    bool exact = false;
    if (rel && !b.iv.top && b.iv.lo == b.iv.hi && b.iv.lo != 0 &&
        excludes_div_overflow(a.iv, b.iv) && !a.cg.bot) {
        const int64_t k = b.iv.lo;
        const uint64_t abs_k = static_cast<uint64_t>(k < 0 ? -static_cast<__int128>(k) : k);
        if (a.cg.m == 0) exact = static_cast<int64_t>(a.cg.r) % k == 0;
        else if (a.cg.m >= 2 && a.cg.r == 0 && a.cg.m % abs_k == 0)
            exact = !a.iv.top || std::has_single_bit(abs_k);
    }
    d.safe = pos_ops || neg_ops || exact;
    if (pos_ops) {
        d.res.iv = is_div ? div_iv(a.iv, b.iv) : mod_iv(a.iv, b.iv);
        if (rel && !is_div && b.iv.lo == b.iv.hi && !a.cg.bot && !a.iv.top) {
            const uint64_t k = static_cast<uint64_t>(b.iv.lo);
            if (a.cg.m == 0 || (a.cg.m >= 2 && a.cg.m % k == 0))
                d.res = const_av(static_cast<int64_t>(a.cg.r % k));
        }
        d.why = "divisor > 0 and dividend >= 0";
    } else if (neg_ops) {
        d.why = "divisor < 0, dividend <= 0, and `INT64_MIN / -1` excluded";
    } else if (exact) {
        if (!is_div) d.res = const_av(0);
        d.why = "congruence proves exact divisibility with a non-zero divisor";
    } else if (!is_div && positive(b.iv) && !b.iv.top) {
        d.res.iv = rng(0, b.iv.hi - 1);
    } else if (!is_div && negative(b.iv) && !b.iv.top) {
        d.res.iv = rng(b.iv.lo + 1, 0);
    }
    if (rel && !d.safe) {
        d.nonzero = positive(b.iv) || negative(b.iv) ||
                    (!b.cg.bot && b.cg.m >= 2 && b.cg.r != 0 && (!b.iv.top || std::has_single_bit(b.cg.m)));
        if (d.nonzero) d.why = "divisor proven non-zero";
    }
    return d;
}

inline bool cap_hi(IV &x, __int128 h) {
    if (h >= INT64_MAX) return true;
    if (h < INT64_MIN) return false;
    x = x.top ? rng(INT64_MIN, static_cast<int64_t>(h)) : rng(x.lo, std::min<int64_t>(x.hi, static_cast<int64_t>(h)));
    return !is_empty(x);
}

inline bool cap_lo(IV &x, __int128 l) {
    if (l <= INT64_MIN) return true;
    if (l > INT64_MAX) return false;
    x = x.top ? rng(static_cast<int64_t>(l), INT64_MAX) : rng(std::max<int64_t>(x.lo, static_cast<int64_t>(l)), x.hi);
    return !is_empty(x);
}

inline __int128 lo_of(const IV &x) { return x.top ? INT64_MIN : x.lo; }
inline __int128 hi_of(const IV &x) { return x.top ? INT64_MAX : x.hi; }

inline std::string dom_text(const AV &a) {
    std::string s = iv_text(a.iv);
    if (!a.cg.bot && a.cg.m >= 2) s += " & (" + cong_text(a.cg) + ")";
    return s;
}
}
