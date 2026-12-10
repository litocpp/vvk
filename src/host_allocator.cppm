module;
#include <vulkan/vk_platform.h>

export module vvk:host_allocator;
import rstd;
import :ffi.vulkan;

export namespace vvk
{
// The callback context must outlive the Vulkan object and its children.
class HostAllocator {
    struct Header;
    rstd::alloc::SharedAllocator allocator_;

    static auto                        header(void* memory) noexcept -> Header&;
    void                               release(Header& allocation) noexcept;
    static VKAPI_ATTR void* VKAPI_CALL allocate(void*, rstd::size_t, rstd::size_t,
                                                VkSystemAllocationScope) noexcept;
    static VKAPI_ATTR void* VKAPI_CALL reallocate(void*, void*, rstd::size_t, rstd::size_t,
                                                  VkSystemAllocationScope) noexcept;
    static VKAPI_ATTR void VKAPI_CALL  free(void*, void*) noexcept;

public:
    explicit HostAllocator(rstd::alloc::SharedAllocator allocator);
    HostAllocator(const HostAllocator&)                    = delete;
    auto operator=(const HostAllocator&) -> HostAllocator& = delete;

    auto callbacks() noexcept -> VkAllocationCallbacks;
};
} // namespace vvk
