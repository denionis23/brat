#pragma once

#include <stdexcept>
#include <string>
#include <vector>

#include "ast.h"

struct ParseError : std::runtime_error {
    uint32_t line;
    ParseError(std::string msg, uint32_t line)
        : std::runtime_error(std::move(msg)), line(line) {}
};

struct ParseOut {
    std::vector<StmtP> body;
    std::vector<std::pair<uint32_t, std::string>> stray;
};

ParseOut parse(std::string_view src, uint32_t start_line = 1);
