#pragma once
// A mod's profile (mod.json) as read by every Hub: the Hub DLL, which takes it
// from the game's memory, and the one drawn in the game. It is parsed once into
// memory the caller supplies, with no allocation, then read with Ref.
//
// Reads follow the profile's conventions: a missing value, or one of another
// type, gives the fallback the reader names.
#include <stddef.h>
#include <stdint.h>

namespace modrelay::ui {

enum class Type : uint8_t { Invalid, Null, False, True, Number, String, Array, Object };

struct Node {
    const char* key;   // member name, NUL-terminated (null for array items)
    const char* text;  // string or number text, NUL-terminated
    uint16_t first, next, count;
    Type type;
    bool integer;      // a number written without fraction or exponent
};

class Document;
struct RefIterator;

class Ref {
public:
    Ref() = default;
    Ref(const Document* document, uint16_t index) : document_(document), index_(index) {}
    explicit operator bool() const { return type() != Type::Invalid; }
    Type type() const;
    bool is_object() const { return type() == Type::Object; }
    bool is_array() const { return type() == Type::Array; }
    bool is_string() const { return type() == Type::String; }
    bool is_bool() const { return type() == Type::True || type() == Type::False; }
    bool is_number() const { return type() == Type::Number; }
    bool is_integer() const;
    // The member named key of an object (invalid when absent).
    Ref operator[](const char* key) const;
    const char* key() const;
    // Items of an array or members of an object, in order.
    unsigned size() const;
    Ref first() const;
    Ref next() const;

    // This value, or the fallback when it has another type.
    const char* string(const char* fallback) const;
    bool boolean(bool fallback) const;
    double number(double fallback) const;
    int32_t integer(int32_t fallback) const;

    RefIterator begin() const;
    RefIterator end() const;

private:
    friend struct RefIterator;
    const Node* node() const;
    const Document* document_ = nullptr;
    uint16_t index_ = 0;
};

struct RefIterator {
    Ref ref;
    Ref operator*() const { return ref; }
    RefIterator& operator++() { ref = ref.next(); return *this; }
    bool operator!=(const RefIterator& other) const {
        return ref.index_ != other.ref.index_ || ref.document_ != other.ref.document_;
    }
};
inline RefIterator Ref::begin() const { return {first()}; }
inline RefIterator Ref::end() const { return {Ref()}; }

class Document {
public:
    // Parses size bytes of JSON text. nodes: one per value; strings: at least
    // size + capacity bytes, for every string and number made NUL-terminated.
    bool parse(const char* text, size_t size, Node* nodes, uint16_t capacity, char* strings, size_t strings_size);
    Ref root() const { return count_ ? Ref(this, 0) : Ref(); }
    unsigned count() const { return count_; }

private:
    friend class Ref;
    const Node* nodes_ = nullptr;
    uint16_t count_ = 0;
};

// Reads of an object's member, with the fallback for an absent or mistyped one.
const char* text(Ref object, const char* key, const char* fallback);
bool flag(Ref object, const char* key, bool fallback);
double number(Ref object, const char* key, double fallback);
int32_t integer(Ref object, const char* key, int32_t fallback);
// A label: its text, or {"en": ..., "fr": ...} in the language asked for, then
// in English, then empty.
const char* label(Ref entry, const char* field, const char* language);

}
