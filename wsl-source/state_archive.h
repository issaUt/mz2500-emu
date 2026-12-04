#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

class StateArchive {
public:
    StateArchive(std::vector<std::uint8_t>& storage, bool restore)
        : storage(storage), restoring(restore) {}

    bool reading() const { return restoring; }
    bool complete() const { return valid && (!restoring || cursor == storage.size()); }
    void require(bool condition) { valid = valid && condition; }

    template<class... Fields>
    void operator()(Fields&... fields) { (field(fields), ...); }

    void bytes(std::uint8_t* data, std::size_t size)
    {
        if (!valid || size == 0) return;
        if (!restoring) storage.insert(storage.end(), data, data + size);
        else if (size <= storage.size() - cursor) {
            std::memcpy(data, storage.data() + cursor, size);
            cursor += size;
        } else valid = false;
    }

    void buffer(std::vector<std::uint8_t>& buffer, std::uint32_t limit)
    {
        auto size = static_cast<std::uint32_t>(buffer.size());
        field(size);
        require(size <= limit);
        if (!valid) return;
        if (restoring) buffer.resize(size);
        bytes(buffer.data(), size);
    }

private:
    void field(bool& value)
    {
        std::uint8_t byte = value;
        field(byte);
        require(byte <= 1);
        if (restoring && valid) value = byte != 0;
    }

    template<class T>
    std::enable_if_t<std::is_arithmetic_v<T>> field(T& value)
    {
        // The snapshot version identifies this machine layout and encoding.
        bytes(reinterpret_cast<std::uint8_t*>(&value), sizeof(value));
    }

    template<class T, std::size_t Size>
    void field(std::array<T, Size>& values)
    {
        if constexpr (std::is_same_v<T, std::uint8_t>) bytes(values.data(), Size);
        else for (auto& value : values) field(value);
    }

    std::vector<std::uint8_t>& storage;
    std::size_t cursor = 0;
    bool restoring;
    bool valid = true;
};

inline std::uint64_t state_hash(const std::uint8_t* data, std::size_t size)
{
    std::uint64_t result = 14695981039346656037ull;
    for (std::size_t i = 0; i < size; ++i) result = (result ^ data[i]) * 1099511628211ull;
    return result;
}
