#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ast.h"

namespace ir {
struct Proof {
    std::string fn;
    int line = 0;
    std::string text;
};

struct Result {
    std::set<const Expr *> unchecked;
    std::set<const Expr *> nonzero_div;
    std::set<const Expr *> unchecked_idx;
    std::set<const Stmt *> unchecked_setidx;
    std::vector<Proof> proofs;
};

struct FnSummary {
    bool valid = false;
    bool top = true;
    int64_t lo = 0, hi = 0;
    uint64_t mod = 1;
    uint64_t rem = 0;
};

bool analyze(const std::string &fn, const std::vector<Param> &params,
             const std::set<std::string> &vec_params, const std::vector<StmtP> &body, int level,
             const std::map<std::string, FnSummary> &summaries, Result &out,
             FnSummary *summary = nullptr);
}
