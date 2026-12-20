#include "core/json.h"

#include <charconv>

namespace atom::json {

namespace {

constexpr int kMaxDepth = 32;

void appendUtf8(std::string& out, uint32_t code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | code >> 6);
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | code >> 12);
        out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | code >> 18);
        out += static_cast<char>(0x80 | (code >> 12 & 0x3F));
        out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : at_(text.data()), end_(text.data() + text.size()) {}

    bool document(Value& out) { return value(out, 0) && (skipSpace(), at_ == end_); }

private:
    void skipSpace() {
        while (at_ != end_ && (*at_ == ' ' || *at_ == '\t' || *at_ == '\r' || *at_ == '\n')) ++at_;
    }
    bool take(char c) {
        if (at_ == end_ || *at_ != c) return false;
        ++at_;
        return true;
    }
    bool takeNext(char c) { skipSpace(); return take(c); }
    bool word(std::string_view expected) {
        if (static_cast<size_t>(end_ - at_) < expected.size() || std::string_view(at_, expected.size()) != expected) return false;
        at_ += expected.size();
        return true;
    }

    bool value(Value& out, int depth) {
        skipSpace();
        if (at_ == end_ || depth > kMaxDepth) return false;
        switch (*at_) {
            case '{': out.type = Value::Type::Object; return object(out, depth);
            case '[': out.type = Value::Type::Array; return array(out, depth);
            case '"': out.type = Value::Type::String; return string(out.string);
            case 't': out.type = Value::Type::Bool; out.boolean = true; return word("true");
            case 'f': out.type = Value::Type::Bool; return word("false");
            case 'n': return word("null");
            default: out.type = Value::Type::Number; return number(out.number);
        }
    }

    bool object(Value& out, int depth) {
        ++at_;
        if (takeNext('}')) return true;
        do {
            skipSpace();
            if (!string(out.keys.emplace_back()) || !takeNext(':') || !value(out.items.emplace_back(), depth + 1)) return false;
        } while (takeNext(','));
        return take('}');
    }

    bool array(Value& out, int depth) {
        ++at_;
        if (takeNext(']')) return true;
        do {
            if (!value(out.items.emplace_back(), depth + 1)) return false;
        } while (takeNext(','));
        return take(']');
    }

    bool number(double& out) {
        const char* const digit = *at_ == '-' ? at_ + 1 : at_;
        if (digit == end_ || *digit < '0' || *digit > '9') return false;   // from_chars would take "inf"
        const auto [next, error] = std::from_chars(at_, end_, out);
        at_ = next;
        return error == std::errc{};
    }

    bool string(std::string& out) {
        if (!take('"')) return false;
        for (;;) {
            const char* const start = at_;
            while (at_ != end_ && *at_ != '"' && *at_ != '\\' && static_cast<unsigned char>(*at_) >= 0x20) ++at_;
            out.append(start, at_);
            if (take('"')) return true;
            if (!take('\\') || !escape(out)) return false;
        }
    }

    bool escape(std::string& out) {
        if (at_ == end_) return false;
        switch (*at_++) {
            case '"': out += '"'; return true;
            case '\\': out += '\\'; return true;
            case '/': out += '/'; return true;
            case 'b': out += '\b'; return true;
            case 'f': out += '\f'; return true;
            case 'n': out += '\n'; return true;
            case 'r': out += '\r'; return true;
            case 't': out += '\t'; return true;
            case 'u': return unicode(out);
            default: return false;
        }
    }

    bool hex4(uint32_t& out) {
        if (end_ - at_ < 4) return false;
        const auto [next, error] = std::from_chars(at_, at_ + 4, out, 16);
        if (error != std::errc{} || next != at_ + 4) return false;
        at_ = next;
        return true;
    }

    bool unicode(std::string& out) {
        uint32_t code = 0;
        if (!hex4(code)) return false;
        if (code >= 0xD800 && code < 0xDC00) {
            uint32_t low = 0;
            if (!word("\\u") || !hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        } else if (code >= 0xDC00 && code < 0xE000) {
            return false;
        }
        appendUtf8(out, code);
        return true;
    }

    const char* at_;
    const char* end_;
};

}  // namespace

const Value* Value::find(std::string_view key) const {
    for (size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key) return &items[i];
    return nullptr;
}

std::string_view Value::text(std::string_view key) const {
    const Value* member = find(key);
    return member && member->type == Type::String ? std::string_view(member->string) : std::string_view();
}

bool Value::isTrue(std::string_view key) const {
    const Value* member = find(key);
    return member && member->boolean;
}

const std::vector<Value>& Value::array(std::string_view key) const {
    static const std::vector<Value> none;
    const Value* member = find(key);
    return member && member->type == Type::Array ? member->items : none;
}

std::optional<Value> parse(std::string_view text) {
    std::optional<Value> root(std::in_place);
    if (!Parser(text).document(*root)) root.reset();
    return root;
}

}  // namespace atom::json
