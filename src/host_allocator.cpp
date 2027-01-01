module;
#include <vulkan/vk_platform.h>

module vvk;
import rstd;

using namespace rstd::prelude;

namespace vvk
{
using rstd::alloc::Layout;

struct HostAllocator::Header {
    Layout layout;
    usize  offset, size;
};

HostAllocator::HostAllocator(rstd::alloc::SharedAllocator allocator)
    : allocator_(rstd::move(allocator)) {}

auto HostAllocator::header(void* memory) noexcept -> Header& {
    return *reinterpret_cast<Header*>(static_cast<char*>(memory) - sizeof(Header));
}

void HostAllocator::release(Header& allocation) noexcept {
    auto* memory = reinterpret_cast<char*>(&allocation) + sizeof(Header);
    [[unsafe]] {
        allocator_.deallocate(memory - allocation.offset.to_primitive(), allocation.layout);
    }
}

VKAPI_ATTR void* VKAPI_CALL HostAllocator::allocate(void* user, rstd::size_t size,
                                                    rstd::size_t alignment,
                                                    VkSystemAllocationScope) noexcept {
    // Turnip can request zero bytes during queue submission and treat null as OOM.
    // Keep the header and alignment padding so the result can still be freed.
    auto payload = Layout::from_size_align(usize(size), usize(alignment));
    if (! payload) return nullptr;
    const auto aligned_to = payload->align().max(usize(alignof(Header)));
    auto       padded     = payload->size().checked_add(aligned_to - usize(1));
    if (! padded) return nullptr;
    auto length = padded->checked_add(usize(sizeof(Header)));
    if (! length) return nullptr;
    auto layout = Layout::from_size_align(*length, usize(alignof(Header)));
    if (! layout) return nullptr;

    auto& owner      = *static_cast<HostAllocator*>(user);
    auto  allocation = owner.allocator_.allocate(*layout);
    if (allocation.is_err()) return nullptr;
    auto*      start   = static_cast<char*>(allocation->pointer) + sizeof(Header);
    const auto address = reinterpret_cast<rstd::uintptr_t>(start);
    const auto padding = (rstd::uintptr_t(0) - address) & (aligned_to.to_primitive() - 1);
    auto*      memory  = start + padding;
    ::new (memory - sizeof(Header))
        Header { *layout, usize(sizeof(Header) + padding), usize(size) };
    return memory;
}

VKAPI_ATTR void VKAPI_CALL HostAllocator::free(void* user, void* memory) noexcept {
    if (! memory) return;
    auto& owner = *static_cast<HostAllocator*>(user);
    owner.release(header(memory));
}

VKAPI_ATTR void* VKAPI_CALL HostAllocator::reallocate(void* user, void* memory, rstd::size_t size,
                                                      rstd::size_t            alignment,
                                                      VkSystemAllocationScope scope) noexcept {
    if (! size) {
        free(user, memory);
        return nullptr;
    }
    auto* replacement = allocate(user, size, alignment, scope);
    if (replacement && memory) {
        [[unsafe]] {
            (void)rstd::mem::memcpy(replacement, memory, header(memory).size.min(usize(size)));
        }
        free(user, memory);
    }
    return replacement;
}

auto HostAllocator::callbacks() noexcept -> VkAllocationCallbacks {
    return { this, allocate, reallocate, free, nullptr, nullptr };
}
} // namespace vvk
