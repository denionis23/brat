#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

inline constexpr char kCutShortString[] =
    R"BRAT(string literal looks cut short: a `{...}` placeholder stops at a bare `"`, so `"{e[\"hits\"]}"` is not the placeholder it looks like (help: `"{e.hits}"`, or `let hits = e["hits"]` then `"{hits}"`; a quote inside a call is fine: `"{m.get(\"hits\")}"`))BRAT";

inline bool is_plugin_call(std::string_view name) {
    return name == "lib_open" || name == "lib_sym" || name == "lib_close" || name == "call";
}

inline constexpr std::string_view trim_sv(std::string_view raw) {
    const size_t b = raw.find_first_not_of(" \t\r\n");
    if (b == std::string_view::npos) return {};
    const size_t z = raw.find_last_not_of(" \t\r\n");
    return raw.substr(b, z - b + 1);
}

inline std::string trim_type_ann(std::string_view raw) {
    return std::string(trim_sv(raw));
}

inline std::string unwrap_adt_ann(std::string_view raw) {
    const std::string_view a = trim_sv(raw);
    if (a.size() > 8 && a.starts_with("Option[") && a.back() == ']')
        return std::string(trim_sv(a.substr(7, a.size() - 8)));
    if (a.size() > 8 && a.starts_with("Result[") && a.back() == ']') {
        const std::string_view inner = a.substr(7, a.size() - 8);
        int depth = 0;
        for (size_t i = 0; i < inner.size(); ++i) {
            if (inner[i] == '[' || inner[i] == '(') ++depth;
            else if (inner[i] == ']' || inner[i] == ')') --depth;
            else if (inner[i] == ',' && depth == 0)
                return std::string(trim_sv(inner.substr(0, i)));
        }
        return std::string(trim_sv(inner));
    }
    return std::string(a);
}

inline std::string container_elem_ann(std::string_view raw) {
    const std::string_view a = trim_sv(raw);
    if (a.size() > 5 && a.starts_with("vec[") && a.back() == ']')
        return std::string(trim_sv(a.substr(4, a.size() - 5)));
    if (a.size() > 5 && a.starts_with("map[") && a.back() == ']') {
        const std::string_view inner = a.substr(4, a.size() - 5);
        size_t comma = std::string_view::npos;
        int depth = 0;
        for (size_t i = 0; i < inner.size(); ++i) {
            const char c = inner[i];
            if (c == '[' || c == '(') ++depth;
            else if ((c == ']' || c == ')') && depth > 0) --depth;
            else if (c == ',' && depth == 0) { comma = i; break; }
        }
        return std::string(trim_sv(comma == std::string_view::npos ? inner : inner.substr(comma + 1)));
    }
    return {};
}

inline constexpr bool is_copy_scalar_ann(std::string_view a) {
    return a == "i8" || a == "u8" || a == "i16" || a == "u16" ||
           a == "i32" || a == "u32" || a == "i64" || a == "u64" ||
           a == "usize" || a == "isize" || a == "f32" || a == "f64" ||
           a == "bool";
}

inline constexpr bool is_numeric_ann(std::string_view a) {
    return a != "bool" && is_copy_scalar_ann(a);
}

inline constexpr bool is_insert_mutator(std::string_view m) {
    return m == "push" || m == "ins" || m == "set";
}

inline constexpr bool is_inplace_mutator(std::string_view m) {
    return m == "pop" || m == "sort" || m == "sort_by" || m == "del" || m == "swap";
}

inline constexpr bool is_vec_map_mutator(std::string_view m) {
    return is_insert_mutator(m) || is_inplace_mutator(m);
}

inline constexpr bool is_cap_mutator(std::string_view m) {
    return is_vec_map_mutator(m) || m == "clear";
}

inline constexpr bool is_ptr_write_builtin(std::string_view n) {
    return n == "ptr_write_i64" || n == "ptr_write_i32" ||
           n == "ptr_write_f64" || n == "ptr_write_f32" ||
           n == "ptr_write_u8" || n == "ptr_write_str" ||
           n == "ptr_write_ptr" || n == "ptr_write_struct" ||
           n == "slice_set";
}

inline constexpr bool is_ptr_read_builtin(std::string_view n) {
    return n == "ptr_read_i64" || n == "ptr_read_i32" ||
           n == "ptr_read_f64" || n == "ptr_read_f32" ||
           n == "ptr_read_u8" || n == "ptr_read_str" ||
           n == "ptr_read_ptr" || n == "ptr_read_struct";
}

inline constexpr bool is_cmp_op(std::string_view op) {
    return op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=";
}

inline constexpr bool is_scalar_result_op(std::string_view op) {
    return is_cmp_op(op) || op == "-" || op == "/" || op == "%" || op == "&" || op == "|" || op == "^" ||
           op == "<<" || op == ">>";
}

inline constexpr bool is_scalar_only_builtin(std::string_view n) {
    return n == "own" || n == "len" ||
           n == "is_ok" || n == "is_err" || n == "is_some" || n == "is_none" ||
           n == "is_vec" || n == "is_str" || n == "is_map" ||
           n == "is_bool" || n == "is_int" || n == "is_float" ||
           n == "__stag_is" || n == "__shas" ||
           n == "ptr_is_null" || n == "ptr_read_i64" || n == "ptr_read_i32" ||
           n == "ptr_read_f64" || n == "ptr_read_f32" || n == "ptr_read_u8" ||
           n == "re_match" || n == "fs_exists" || n == "fs_is_dir" ||
           n == "sbuf_len" || n == "slice_len" ||
           n == "time_ms" || n == "mono_ns" || n == "errno" || n == "i64" || n == "f64" ||
           n == "ord";
}

inline std::vector<std::string> split_type_list(std::string_view text) {
    std::vector<std::string> parts;
    size_t start = 0;
    int depth = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '(' || text[i] == '[') ++depth;
        else if (text[i] == ')' || text[i] == ']') --depth;
        else if (text[i] == ',' && depth == 0) {
            const std::string_view part = trim_sv(text.substr(start, i - start));
            if (!part.empty()) parts.emplace_back(part);
            start = i + 1;
        }
    }
    const std::string_view tail = trim_sv(text.substr(start));
    if (!tail.empty()) parts.emplace_back(tail);
    return parts;
}
