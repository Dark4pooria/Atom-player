// Minimal JSON reader for the release feeds. Never throws on bad input; nesting is bounded.
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace atom::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;                 // UTF-8
    std::vector<std::string> keys;      // objects: keys[i] names items[i]
    std::vector<Value> items;

    const Value* find(std::string_view key) const;          // nullptr if this is no object or has no such key
    std::string_view text(std::string_view key) const;      // string member, else ""
    bool isTrue(std::string_view key) const;
    const std::vector<Value>& array(std::string_view key) const;   // array member, else an empty one
};

std::optional<Value> parse(std::string_view text);

}  // namespace atom::json
