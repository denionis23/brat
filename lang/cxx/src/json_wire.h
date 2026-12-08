#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace json_wire {
inline constexpr size_t kMaxJsonNodes = 1048576u;

enum class JKind : uint8_t {
    Null = 0,
    Bool = 1,
    Int = 2,
    Float = 3,
    StrRaw = 4,
    StrArena = 5,
    Array = 6,
    Object = 7,
};

struct TapeNode {
    JKind kind = JKind::Null;
    uint8_t flags = 0;
    uint32_t next_sibling = 0;
    uint32_t first_child = 0;
    uint32_t count = 0;
    uint32_t raw_off = 0;
    uint32_t raw_len = 0;
    union {
        int64_t i64;
        double f64;
    } num{0};
};

class JsonTape {
public:
    JsonTape() {
        nodes_.reserve(256);
        nodes_.push_back(TapeNode{});
        arena_.reserve(16384);
    }

    bool parse(std::string_view src);

    std::string_view error() const { return err_; }
    uint32_t root() const { return root_; }
    const TapeNode &at(uint32_t idx) const { return nodes_[idx < nodes_.size() ? idx : 0]; }

    bool is_null(uint32_t idx) const {
        return idx == 0 || idx >= nodes_.size() || nodes_[idx].kind == JKind::Null;
    }
    bool is_bool(uint32_t idx) const {
        return idx != 0 && idx < nodes_.size() && nodes_[idx].kind == JKind::Bool;
    }
    bool is_array(uint32_t idx) const {
        return idx != 0 && idx < nodes_.size() && nodes_[idx].kind == JKind::Array;
    }
    bool is_object(uint32_t idx) const {
        return idx != 0 && idx < nodes_.size() && nodes_[idx].kind == JKind::Object;
    }
    bool is_string(uint32_t idx) const {
        return idx != 0 && idx < nodes_.size() &&
               (nodes_[idx].kind == JKind::StrRaw || nodes_[idx].kind == JKind::StrArena);
    }

    bool bool_val(uint32_t idx, bool fallback = false) const {
        return is_bool(idx) ? (nodes_[idx].num.i64 != 0) : fallback;
    }

    bool exact_int32(uint32_t idx, int &out) const;
    int int_or(uint32_t idx, int fallback = 0) const;

    std::string_view str_view(uint32_t idx) const;

    std::string_view raw_json_slice(uint32_t idx) const;

    uint32_t get(uint32_t obj_idx, std::string_view key) const;

private:
    std::string_view src_;
    std::vector<TapeNode> nodes_;
    std::string arena_;
    uint32_t root_ = 0;
    std::string_view err_;
};

class JsonWriter {
public:
    JsonWriter() { buf_.reserve(65536); }

    void reset() {
        buf_.clear();
        need_comma_ = false;
    }

    std::string_view view() const { return buf_; }
    size_t size() const { return buf_.size(); }
    const char *data() const { return buf_.data(); }

    void begin_obj() {
        comma_if_needed();
        buf_.push_back('{');
        need_comma_ = false;
    }
    void end_obj() {
        buf_.push_back('}');
        need_comma_ = true;
    }
    void begin_arr() {
        comma_if_needed();
        buf_.push_back('[');
        need_comma_ = false;
    }
    void end_arr() {
        buf_.push_back(']');
        need_comma_ = true;
    }

    void key(std::string_view k) {
        comma_if_needed();
        write_escaped_string(buf_, k);
        buf_.push_back(':');
        need_comma_ = false;
    }

    template <size_t N>
    void key_lit(const char (&lit)[N]) {
        comma_if_needed();
        buf_.push_back('"');
        buf_.append(lit, N - 1);
        buf_.append("\":", 2);
        need_comma_ = false;
    }

    void str(std::string_view s) {
        comma_if_needed();
        write_escaped_string(buf_, s);
        need_comma_ = true;
    }

    void int64(int64_t v);
    void uint64(uint64_t v);
    void boolean(bool v) {
        comma_if_needed();
        if (v) buf_.append("true", 4);
        else buf_.append("false", 5);
        need_comma_ = true;
    }
    void null_val() {
        comma_if_needed();
        buf_.append("null", 4);
        need_comma_ = true;
    }
    void raw_value(std::string_view raw) {
        comma_if_needed();
        if (raw.empty()) buf_.append("null", 4);
        else buf_.append(raw.data(), raw.size());
        need_comma_ = true;
    }

    static void write_escaped_string(std::string &out, std::string_view s);

private:
    std::string buf_;
    bool need_comma_ = false;

    void comma_if_needed() {
        if (need_comma_) buf_.push_back(',');
    }
};
}
