#pragma once

#include <string>
#include <vector>

#include "ast.h"
#include "borrow.h"

std::vector<BorrowDiag> parfor_rules(const std::vector<StmtP> &body,
                                     const FnTable &funcs);
