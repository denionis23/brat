#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "ast.h"
#include "ir.h"

namespace codegen {
struct EmitError : std::runtime_error {
    explicit EmitError(const std::string &m) : std::runtime_error(m) {}
};

std::string emit_program(const std::vector<StmtP> &prog, const std::string &base, int opt = 0,
                         std::vector<ir::Proof> *proofs = nullptr,
                         const std::string &target = "",
                         bool trace_lines = false,
                         bool debug_lines = false,
                         const std::string &root_file = "",
                         const std::map<const Stmt *, std::string> *stmt_files = nullptr,
                         const std::map<std::string, std::string> *fn_files = nullptr,
                         std::vector<std::string> *no_c_symbol = nullptr);

std::vector<std::string> extern_libs(const std::vector<StmtP> &prog);
}
