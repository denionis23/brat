#pragma once

#include <string>
#include <vector>

#include "ast.h"
#include "borrow.h"

std::vector<BorrowDiag> sharing_check(
    const std::vector<StmtP> &body,
    const std::map<std::string, std::map<std::string, std::string>> &extra_structs = {});
