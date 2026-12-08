#pragma once

#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ast.h"

struct ModuleError : std::runtime_error {
    explicit ModuleError(const std::string &msg) : std::runtime_error(msg) {}
};

using ModuleInterface =
    std::map<std::string, std::pair<std::vector<std::string>, std::string>>;

struct SourceFile {
    std::string path;
    std::string src;
    std::vector<StmtP> body;
    std::vector<std::pair<uint32_t, std::string>> stray;
    std::optional<std::string> ns;
    std::vector<std::pair<std::string, size_t>> imports;
    std::map<std::string, std::string> functions;
    std::map<std::string, std::vector<std::optional<std::string>>> callback_params;
    std::set<std::string> pub;
    std::map<std::string, int> pub_ctors;
    std::set<std::string> priv_ctors;
    std::map<std::string, std::string> types;
    std::map<std::string, std::string> locals;
    std::map<std::string, std::pair<std::string, std::string>> reexports;
    std::optional<ModuleInterface> iface;
};

struct ModuleSet {
    std::vector<SourceFile> files;
    std::vector<StmtP> flat;
    std::map<const Stmt *, std::string> stmt_files;
    std::map<std::string, std::string> fn_files;
    bool mangled = false;
};

void set_stdlib_root(const std::string &dir);
ModuleInterface read_interface(const std::string &path);
ModuleSet load_modules(const std::string &path);
void mangle_modules(ModuleSet &set);
void flatten(ModuleSet &set, bool prune_imports = false);
