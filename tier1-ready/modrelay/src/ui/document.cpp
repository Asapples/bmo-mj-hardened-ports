#include <modrelay/ui/document.hpp>

#include <stdlib.h>

namespace modrelay::ui {

// Recursive descent over the text, writing nodes and NUL-terminated strings.
struct Parser {
    const char* at;
    const char* end;
    Node* nodes;
    uint16_t capacity, count;
    char* out;
    char* out_end;

    enum { MaxDepth = 32 };

    void space() {
        while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r')) ++at;
    }
    bool put(char c) {
        if (out == out_end) return false;
        *out++ = c;
        return true;
    }
    bool put_utf8(uint32_t c) {
        if (c < 0x80) return put(char(c));
        if (c < 0x800) return put(char(0xc0 | c >> 6)) && put(char(0x80 | (c & 0x3f)));
        if (c < 0x10000)
            return put(char(0xe0 | c >> 12)) && put(char(0x80 | ((c >> 6) & 0x3f))) && put(char(0x80 | (c & 0x3f)));
        return put(char(0xf0 | c >> 18)) && put(char(0x80 | ((c >> 12) & 0x3f))) &&
               put(char(0x80 | ((c >> 6) & 0x3f))) && put(char(0x80 | (c & 0x3f)));
    }
    bool hex4(uint32_t* value) {
        if (end - at < 4) return false;
        *value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = *at++;
            const uint32_t digit = c >= '0' && c <= '9' ? uint32_t(c - '0') : c >= 'a' && c <= 'f' ? uint32_t(c - 'a' + 10)
                                 : c >= 'A' && c <= 'F' ? uint32_t(c - 'A' + 10) : 16u;
            if (digit > 15) return false;
            *value = *value << 4 | digit;
        }
        return true;
    }
    // A string after its opening quote, copied with its escapes decoded.
    const char* string() {
        const char* start = out;
        while (at < end && *at != '"') {
            const unsigned char c = static_cast<unsigned char>(*at++);
            if (c < 0x20) return nullptr;
            if (c != '\\') {
                if (!put(char(c))) return nullptr;
                continue;
            }
            if (at == end) return nullptr;
            const char e = *at++;
            char plain = 0;
            switch (e) {
            case '"': plain = '"'; break;
            case '\\': plain = '\\'; break;
            case '/': plain = '/'; break;
            case 'b': plain = '\b'; break;
            case 'f': plain = '\f'; break;
            case 'n': plain = '\n'; break;
            case 'r': plain = '\r'; break;
            case 't': plain = '\t'; break;
            case 'u': {
                uint32_t code;
                if (!hex4(&code)) return nullptr;
                if (code >= 0xd800 && code <= 0xdbff) {
                    uint32_t low;
                    if (end - at < 2 || at[0] != '\\' || at[1] != 'u') return nullptr;
                    at += 2;
                    if (!hex4(&low) || low < 0xdc00 || low > 0xdfff) return nullptr;
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                } else if (code >= 0xdc00 && code <= 0xdfff) {
                    return nullptr;
                }
                if (!put_utf8(code)) return nullptr;
                continue;
            }
            default: return nullptr;
            }
            if (!put(plain)) return nullptr;
        }
        if (at == end) return nullptr;
        ++at;
        return put(0) ? start : nullptr;
    }
    bool digits() {
        const char* start = at;
        while (at < end && *at >= '0' && *at <= '9') ++at;
        return at != start;
    }
    // JSON's number grammar; the text is kept for the readers.
    bool number(Node& node) {
        const char* start = at;
        if (*at == '-') ++at;
        if (at == end) return false;
        if (*at == '0') ++at;
        else if (!digits()) return false;
        node.integer = true;
        if (at < end && *at == '.') {
            ++at;
            if (!digits()) return false;
            node.integer = false;
        }
        if (at < end && (*at == 'e' || *at == 'E')) {
            ++at;
            if (at < end && (*at == '+' || *at == '-')) ++at;
            if (!digits()) return false;
            node.integer = false;
        }
        node.text = out;
        for (const char* c = start; c < at; ++c)
            if (!put(*c)) return false;
        return put(0);
    }
    bool literal(const char* word) {
        for (; *word; ++word, ++at)
            if (at == end || *at != *word) return false;
        return true;
    }
    // One value; its index in *index.
    bool value(int depth, const char* key, uint16_t* index) {
        space();
        if (at == end || count == capacity || depth > MaxDepth) return false;
        *index = count;
        Node& node = nodes[count++];
        node = {key, nullptr, 0, 0, 0, Type::Invalid, false};
        const char c = *at;
        if (c == '{' || c == '[') {
            const bool object = c == '{';
            node.type = object ? Type::Object : Type::Array;
            ++at;
            space();
            if (at < end && *at == (object ? '}' : ']')) {
                ++at;
                return true;
            }
            uint16_t last = 0;
            for (;;) {
                const char* name = nullptr;
                if (object) {
                    space();
                    if (at == end || *at != '"') return false;
                    ++at;
                    if (!(name = string())) return false;
                    space();
                    if (at == end || *at != ':') return false;
                    ++at;
                }
                uint16_t child;
                if (!value(depth + 1, name, &child)) return false;
                if (last) nodes[last].next = child;
                else node.first = child;
                last = child;
                ++node.count;
                space();
                if (at == end) return false;
                if (*at == ',') { ++at; continue; }
                if (*at == (object ? '}' : ']')) { ++at; return true; }
                return false;
            }
        }
        if (c == '"') {
            ++at;
            node.type = Type::String;
            return (node.text = string()) != nullptr;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            node.type = Type::Number;
            return number(node);
        }
        if (c == 't') { node.type = Type::True; return literal("true"); }
        if (c == 'f') { node.type = Type::False; return literal("false"); }
        if (c == 'n') { node.type = Type::Null; return literal("null"); }
        return false;
    }
};

bool Document::parse(const char* text, size_t size, Node* nodes, uint16_t capacity, char* strings, size_t strings_size) {
    nodes_ = nodes;
    count_ = 0;
    // A UTF-8 byte order mark is allowed, as in the files the profiles come from.
    if (size >= 3 && (unsigned char)text[0] == 0xef && (unsigned char)text[1] == 0xbb && (unsigned char)text[2] == 0xbf) {
        text += 3;
        size -= 3;
    }
    Parser parser{text, text + size, nodes, capacity, 0, strings, strings + strings_size};
    uint16_t root;
    if (!parser.value(0, nullptr, &root)) return false;
    parser.space();
    if (parser.at != parser.end) return false;
    count_ = parser.count;
    return true;
}

const Node* Ref::node() const {
    return document_ && index_ < document_->count_ ? &document_->nodes_[index_] : nullptr;
}
Type Ref::type() const {
    const Node* n = node();
    return n ? n->type : Type::Invalid;
}
bool Ref::is_integer() const {
    const Node* n = node();
    return n && n->type == Type::Number && n->integer;
}
static bool same(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
Ref Ref::operator[](const char* key) const {
    if (!is_object()) return {};
    for (Ref member : *this)
        if (same(member.key(), key)) return member;
    return {};
}
const char* Ref::key() const {
    const Node* n = node();
    return n && n->key ? n->key : "";
}
unsigned Ref::size() const {
    const Node* n = node();
    return n && (n->type == Type::Array || n->type == Type::Object) ? n->count : 0;
}
Ref Ref::first() const {
    const Node* n = node();
    return n && n->first ? Ref(document_, n->first) : Ref();
}
Ref Ref::next() const {
    const Node* n = node();
    return n && n->next ? Ref(document_, n->next) : Ref();
}
const char* Ref::string(const char* fallback) const {
    return is_string() ? node()->text : fallback;
}
bool Ref::boolean(bool fallback) const {
    const Type t = type();
    return t == Type::True ? true : t == Type::False ? false : fallback;
}

// The number's text as a double, rounded as JSON readers round it: directly
// when the digits and the power of ten are both exact doubles (the profiles'
// short decimals), else by the C library (C locale: no program sets another).
static double parse_double(const char* text) {
    const char* s = text;
    bool negative = *s == '-';
    if (negative) ++s;
    uint64_t mantissa = 0;
    int scale = 0, digits = 0;
    for (; *s >= '0' && *s <= '9'; ++s) {
        if (digits < 19) { mantissa = mantissa * 10 + uint64_t(*s - '0'); if (mantissa) ++digits; }
        else ++scale;
    }
    if (*s == '.')
        for (++s; *s >= '0' && *s <= '9'; ++s)
            if (digits < 19) { mantissa = mantissa * 10 + uint64_t(*s - '0'); if (mantissa) ++digits; --scale; }
    if (*s == 'e' || *s == 'E') {
        ++s;
        const bool minus = *s == '-';
        if (*s == '+' || *s == '-') ++s;
        int exponent = 0;
        for (; *s >= '0' && *s <= '9'; ++s) if (exponent < 10000) exponent = exponent * 10 + (*s - '0');
        scale += minus ? -exponent : exponent;
    }
    if (digits > 15 || scale > 22 || scale < -22) return strtod(text, nullptr);
    static const double powers[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11,
                                    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    const double value = scale < 0 ? double(mantissa) / powers[-scale] : double(mantissa) * powers[scale];
    return negative ? -value : value;
}

double Ref::number(double fallback) const {
    return is_number() ? parse_double(node()->text) : fallback;
}
int32_t Ref::integer(int32_t fallback) const {
    if (!is_number()) return fallback;
    if (!node()->integer) return int32_t(parse_double(node()->text));
    const char* s = node()->text;
    const bool negative = *s == '-';
    if (negative) ++s;
    int64_t value = 0;
    for (; *s; ++s) value = value * 10 + (*s - '0');
    return int32_t(negative ? -value : value);
}

const char* text(Ref object, const char* key, const char* fallback) { return object[key].string(fallback); }
bool flag(Ref object, const char* key, bool fallback) { return object[key].boolean(fallback); }
double number(Ref object, const char* key, double fallback) { return object[key].number(fallback); }
int32_t integer(Ref object, const char* key, int32_t fallback) { return object[key].integer(fallback); }

const char* label(Ref entry, const char* field, const char* language) {
    const Ref value = entry[field];
    if (value.is_string()) return value.string("");
    return value[language].string(value["en"].string(""));
}

}
