#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <string>

static inline bool valid_addr(std::uint64_t a)
{
    return a >= 0x10000 && a < 0x7FFFFFFFFFFFull;
}

class process_memory final
{
public:
    bool attach(const wchar_t* process_name);
    void detach();
    bool attached() const { return handle_ != nullptr || via_driver_; }

    std::uint32_t pid() const { return pid_; }
    std::uint64_t base() const { return base_; }

    bool read_raw(std::uint64_t address, void* dst, std::size_t size) const;
    bool write_raw(std::uint64_t address, const void* src, std::size_t size) const;

    template <typename T>
    T read(std::uint64_t address) const
    {
        T out{};
        read_raw(address, &out, sizeof(T));
        return out;
    }

    template <typename T>
    bool write(std::uint64_t address, const T& value) const
    {
        return write_raw(address, &value, sizeof(T));
    }

private:
    HANDLE handle_{ nullptr };
    bool via_driver_{ false }; // MyRustDrv: read/write без хэндла процесса
    std::uint32_t pid_{ 0 };
    std::uint64_t base_{ 0 };
};

extern process_memory mem;
