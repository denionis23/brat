#pragma once

#include <map>
#include <string>
#include <vector>

#include "ast.h"
#include "borrow.h"

std::vector<BorrowDiag> cap_verdicts(
    const std::vector<StmtP> &body,
    const std::map<std::string, std::vector<ParamMode>> &sigs = {},
    const std::map<std::string, std::map<std::string, std::string>> &struct_fields = {},
    const std::map<std::string, std::string> &fn_rets = {});
