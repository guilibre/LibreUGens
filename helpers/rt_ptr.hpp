#pragma once

#include <SC_PlugIn.hpp>
#include <cstring>
#include <limits>
#include <memory>

inline InterfaceTable *ft; // NOLINT

template <typename T> struct RTDeleter {
    World *world;
    void operator()(T *p) const noexcept { RTFree(world, p); }
};

template <typename T> using RTPtr = std::unique_ptr<T, RTDeleter<T>>;

template <typename T> auto rt_alloc(World *world, size_t count) -> RTPtr<T> {
    if (count == 0 ||
        count > (std::numeric_limits<size_t>::max() / sizeof(T))) {
        return {nullptr, RTDeleter<T>{world}};
    }
    const auto bytes = count * sizeof(T);
    RTPtr<T> ptr = {
        static_cast<T *>(RTAlloc(world, bytes)),
        RTDeleter<T>{world},
    };
    if (ptr) std::memset(ptr.get(), 0, bytes);
    return ptr;
}
