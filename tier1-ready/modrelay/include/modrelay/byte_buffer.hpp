#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace modrelay {
// A checked cursor for trivially copyable wire values. The caller defines
// field order and byte order; ModRelay does not interpret the payload.
template<bool Write> class ByteBuffer {
public:
    using Byte = std::conditional_t<Write, uint8_t, const uint8_t>;
    using ValueByte = std::conditional_t<Write, const uint8_t, uint8_t>;

    ByteBuffer(Byte* data, size_t capacity) : data_(data), capacity_(capacity) {}

    template<class T> bool transfer(T& value) { return transfer(&value, 1); }

    template<class T> bool transfer(T* values, size_t count) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (count > (capacity_ - used_) / sizeof(T)) return false;
        if (!count) return true;
        const size_t bytes = count * sizeof(T);
        if constexpr (Write) std::memcpy(data_ + used_, values, bytes);
        else std::memcpy(values, data_ + used_, bytes);
        used_ += bytes;
        return true;
    }

    size_t size() const { return used_; }

private:
    Byte* data_;
    size_t capacity_, used_ = 0;
};
}
