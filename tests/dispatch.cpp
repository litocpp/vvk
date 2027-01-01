#include <vulkan/vk_platform.h>
#include <rstd/test/gtest.hpp>
import rstd;
import vvk;
using namespace rstd::prelude;
using namespace rstd::literals;

static_assert(VkFormatFeatureFlags { VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT } != 0);

namespace
{
template<class T>
T Fake(unsigned value) {
    return reinterpret_cast<T>(static_cast<uintptr_t>(value));
}
struct ResolverState {
    const char* missing {};
    const char* queries[512] {};
    unsigned    query_count {}, instance_destroyed {}, device_destroyed {}, calls[2] {};
    unsigned    shader_destroyed {}, shader_bound {}, push_data {}, submit2 {}, timestamps {};
    unsigned    heap_bound {}, descriptors_written {};
    unsigned    pool_resets {}, pool_destroyed {};
    VkCommandPoolResetFlags      pool_reset_flags {};
    VkInstance                   expected_instance { Fake<VkInstance>(1) };
    VkDevice                     expected_device { Fake<VkDevice>(11) };
    VkResult                     create_result { VK_SUCCESS };
    VkInstanceCreateFlags        instance_flags {};
    const VkAllocationCallbacks* expected_allocator {};
    void                         check_allocator(const VkAllocationCallbacks* allocator) const {
        if (! expected_allocator) {
            EXPECT_EQ(allocator, nullptr);
            return;
        }
        ASSERT_NE(allocator, nullptr);
        EXPECT_EQ(allocator->pUserData, expected_allocator->pUserData);
        EXPECT_EQ(allocator->pfnFree, expected_allocator->pfnFree);
    }
    bool queried(const char* name) const {
        for (unsigned i = 0; i < query_count; ++i)
            if ((rstd::ffi::CStr::from_ptr(queries[i]).to_bytes() ==
                 rstd::ffi::CStr::from_ptr(name).to_bytes()))
                return true;
        return false;
    }
    bool record(const char* name) {
        if (query_count < 512) queries[query_count++] = name;
        return ! missing || (rstd::ffi::CStr::from_ptr(missing).to_bytes() !=
                             rstd::ffi::CStr::from_ptr(name).to_bytes());
    }
} state;
void VKAPI_CALL     Uncalled() {}
VkResult VKAPI_CALL ResetCommandPool(VkDevice device, VkCommandPool pool,
                                     VkCommandPoolResetFlags flags) {
    EXPECT_EQ(device, state.expected_device);
    EXPECT_EQ(pool, Fake<VkCommandPool>(77));
    ++state.pool_resets;
    state.pool_reset_flags = flags;
    return state.create_result;
}
void VKAPI_CALL DestroyCommandPool(VkDevice device, VkCommandPool pool,
                                   const VkAllocationCallbacks*) {
    EXPECT_EQ(device, state.expected_device);
    EXPECT_EQ(pool, Fake<VkCommandPool>(77));
    ++state.pool_destroyed;
}
VkResult VKAPI_CALL CreateInstance(const VkInstanceCreateInfo*  info,
                                   const VkAllocationCallbacks* allocator, VkInstance* out) {
    state.check_allocator(allocator);
    state.instance_flags = info->flags;
    if (state.create_result == VK_SUCCESS) *out = state.expected_instance;
    return state.create_result;
}
void VKAPI_CALL DestroyInstance(VkInstance instance, const VkAllocationCallbacks* allocator) {
    state.check_allocator(allocator);
    EXPECT_EQ(instance, state.expected_instance);
    ++state.instance_destroyed;
}
VkResult VKAPI_CALL CreateDevice(VkPhysicalDevice, const VkDeviceCreateInfo*,
                                 const VkAllocationCallbacks* allocator, VkDevice* out) {
    state.check_allocator(allocator);
    if (state.create_result == VK_SUCCESS) *out = state.expected_device;
    return state.create_result;
}
void VKAPI_CALL DestroyDevice(VkDevice device, const VkAllocationCallbacks* allocator) {
    state.check_allocator(allocator);
    EXPECT_EQ(device, state.expected_device);
    ++state.device_destroyed;
}
VkResult VKAPI_CALL CreateShaders(VkDevice device, uint32_t count, const VkShaderCreateInfoEXT*,
                                  const VkAllocationCallbacks*, VkShaderEXT* out) {
    EXPECT_EQ(device, state.expected_device);
    EXPECT_EQ(count, 1u);
    *out = Fake<VkShaderEXT>(33);
    return state.create_result;
}
void VKAPI_CALL DestroyShader(VkDevice device, VkShaderEXT shader, const VkAllocationCallbacks*) {
    EXPECT_EQ(device, state.expected_device);
    EXPECT_EQ(shader, Fake<VkShaderEXT>(33));
    ++state.shader_destroyed;
}
void VKAPI_CALL BindShaders(VkCommandBuffer command, uint32_t count,
                            const VkShaderStageFlagBits* stages, const VkShaderEXT* shaders) {
    EXPECT_EQ(command, Fake<VkCommandBuffer>(44));
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(stages[0], VK_SHADER_STAGE_COMPUTE_BIT);
    EXPECT_EQ(shaders[0], Fake<VkShaderEXT>(33));
    ++state.shader_bound;
}
void VKAPI_CALL PushData(VkCommandBuffer command, const VkPushDataInfoEXT* info) {
    EXPECT_EQ(command, Fake<VkCommandBuffer>(44));
    EXPECT_EQ(info->data.size, 32u);
    ++state.push_data;
}
void VKAPI_CALL BindHeap(VkCommandBuffer command, const VkBindHeapInfoEXT*) {
    EXPECT_EQ(command, Fake<VkCommandBuffer>(44));
    ++state.heap_bound;
}
VkResult VKAPI_CALL WriteDescriptors(VkDevice device, uint32_t count,
                                     const VkResourceDescriptorInfoEXT*,
                                     const VkHostAddressRangeEXT*) {
    EXPECT_EQ(device, state.expected_device);
    state.descriptors_written += count;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL Submit2(VkQueue queue, uint32_t count, const VkSubmitInfo2*, VkFence fence) {
    EXPECT_EQ(queue, Fake<VkQueue>(55));
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(fence, VK_NULL_HANDLE);
    ++state.submit2;
    return VK_SUCCESS;
}
void VKAPI_CALL Timestamp2(VkCommandBuffer command, VkPipelineStageFlags2 stage, VkQueryPool pool,
                           uint32_t query) {
    EXPECT_EQ(command, Fake<VkCommandBuffer>(44));
    EXPECT_EQ(stage, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    EXPECT_EQ(pool, Fake<VkQueryPool>(66));
    EXPECT_EQ(query, 1u);
    ++state.timestamps;
}
void VKAPI_CALL Properties(VkPhysicalDevice, VkPhysicalDeviceProperties* out) {
    out->apiVersion = VK_API_VERSION_1_3;
}
VkResult VKAPI_CALL WaitA(VkDevice device) {
    EXPECT_EQ(device, Fake<VkDevice>(11));
    ++state.calls[0];
    return VK_SUCCESS;
}
VkResult VKAPI_CALL WaitB(VkDevice device) {
    EXPECT_EQ(device, Fake<VkDevice>(22));
    ++state.calls[1];
    return VK_SUCCESS;
}
bool InstanceCommand(const char* name) {
    const auto command = rstd::ffi::CStr::from_ptr(name).to_str().unwrap();
    return command.starts_with("vkGetPhysicalDevice"_str) ||
           command == "vkEnumeratePhysicalDevices"_str ||
           command == "vkEnumerateDeviceExtensionProperties"_str ||
           command == "vkCreateDevice"_str || command == "vkDestroyInstance"_str ||
           command == "vkGetDeviceProcAddr"_str || command == "vkDestroySurfaceKHR"_str ||
           command.contains("DebugUtilsMessenger"_str);
}
PFN_vkVoidFunction VKAPI_CALL DeviceResolver(VkDevice device, const char* name) {
    EXPECT_EQ(device, state.expected_device);
    EXPECT_FALSE(InstanceCommand(name));
    if (! state.record(name)) return nullptr;
    const auto command = rstd::ffi::CStr::from_ptr(name).to_str().unwrap();
    if (command == "vkResetCommandPool"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(ResetCommandPool);
    if (command == "vkDestroyCommandPool"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(DestroyCommandPool);
    if (command == "vkCreateShadersEXT"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(CreateShaders);
    if (command == "vkDestroyShaderEXT"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(DestroyShader);
    if (command == "vkCmdBindShadersEXT"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(BindShaders);
    if (command == "vkCmdPushDataEXT"_str) return reinterpret_cast<PFN_vkVoidFunction>(PushData);
    if (command == "vkCmdBindResourceHeapEXT"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(BindHeap);
    if (command == "vkWriteResourceDescriptorsEXT"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(WriteDescriptors);
    if (command == "vkCmdWriteTimestamp2"_str || command == "vkCmdWriteTimestamp2KHR"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(Timestamp2);
    if (command == "vkQueueSubmit2"_str || command == "vkQueueSubmit2KHR"_str)
        return reinterpret_cast<PFN_vkVoidFunction>(Submit2);
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkDestroyDevice").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(DestroyDevice);
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkDeviceWaitIdle").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(device == Fake<VkDevice>(11) ? WaitA : WaitB);
    return Uncalled;
}
PFN_vkVoidFunction VKAPI_CALL InstanceResolver(VkInstance instance, const char* name) {
    const bool global =
        (rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkCreateInstance").to_bytes()) ||
        rstd::ffi::CStr::from_ptr(name).to_str().unwrap().starts_with("vkEnumerateInstance"_str);
    EXPECT_EQ(instance, global ? VK_NULL_HANDLE : state.expected_instance);
    if (! global) EXPECT_TRUE(InstanceCommand(name));
    if (! state.record(name)) return nullptr;
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkCreateInstance").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(CreateInstance);
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkCreateDevice").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(CreateDevice);
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkDestroyInstance").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(DestroyInstance);
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkGetPhysicalDeviceProperties").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(Properties);
    if ((rstd::ffi::CStr::from_ptr(name).to_bytes() ==
         rstd::ffi::CStr::from_ptr("vkGetDeviceProcAddr").to_bytes()))
        return reinterpret_cast<PFN_vkVoidFunction>(DeviceResolver);
    return Uncalled;
}
VkInstanceCreateInfo InstanceInfo(VkApplicationInfo& app) {
    app            = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    info.pApplicationInfo = &app;
    return info;
}
auto Parent() -> vvk::InstanceDispatch {
    auto global = vvk::LoadGlobal(InstanceResolver).unwrap_unchecked();
    return vvk::LoadInstance(global, state.expected_instance, { .api_version = VK_API_VERSION_1_3 })
        .unwrap_unchecked();
}
} // namespace

TEST(HostAllocator, ZeroSizeAllocationIsAlignedAndFreeable) {
    using rstd::alloc::SharedAllocator;
    using rstd::alloc::VirtualMemoryAllocator;
    auto               mapping = rstd::sync::Arc<VirtualMemoryAllocator>::make();
    vvk::HostAllocator allocator(SharedAllocator::make(mapping.clone()));
    const auto         callbacks = allocator.callbacks();
    constexpr auto     scope     = VK_SYSTEM_ALLOCATION_SCOPE_DEVICE;
    auto*              value     = callbacks.pfnAllocation(callbacks.pUserData, 0, 8, scope);
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(value) % 8, 0u);
    callbacks.pfnFree(callbacks.pUserData, value);
    EXPECT_EQ(mapping->statistics().mapped_bytes, usize());
}

TEST(HostAllocator, PreservesAlignmentAndAllocationOnFailedReallocation) {
    using rstd::alloc::SharedAllocator;
    using rstd::alloc::VirtualMemoryAllocator;
    auto               mapping = rstd::sync::Arc<VirtualMemoryAllocator>::make();
    vvk::HostAllocator allocator(SharedAllocator::make(mapping.clone()));
    const auto         callbacks = allocator.callbacks();
    constexpr auto     scope     = VK_SYSTEM_ALLOCATION_SCOPE_DEVICE;
    auto*              value =
        static_cast<unsigned char*>(callbacks.pfnAllocation(callbacks.pUserData, 16, 8192, scope));
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(value) % 8192, 0u);
    EXPECT_TRUE(mapping->statistics().mapped_bytes > usize());
    value[0] = 42;
    EXPECT_EQ(callbacks.pfnReallocation(
                  callbacks.pUserData, value, usize::MAX.to_primitive(), 8192, scope),
              nullptr);
    EXPECT_EQ(value[0], 42u);
    auto* larger = static_cast<unsigned char*>(
        callbacks.pfnReallocation(callbacks.pUserData, value, 32, 8192, scope));
    ASSERT_NE(larger, nullptr);
    EXPECT_EQ(larger[0], 42u);
    EXPECT_EQ(reinterpret_cast<uintptr_t>(larger) % 8192, 0u);
    EXPECT_EQ(callbacks.pfnReallocation(callbacks.pUserData, larger, 0, 8192, scope), nullptr);
    EXPECT_EQ(mapping->statistics().mapped_bytes, usize());
}

TEST(Dispatch, RequiredCommandsAndDomains) {
    state = {};
    EXPECT_TRUE(vvk::LoadGlobal(nullptr).is_err());
    state.missing = "vkEnumerateInstanceVersion";
    auto global   = vvk::LoadGlobal(InstanceResolver);
    ASSERT_TRUE(global.is_ok());
    auto table = global.unwrap_unchecked();
    EXPECT_EQ(table.vkEnumerateInstanceVersion, nullptr);
    auto instance = vvk::LoadInstance(table, state.expected_instance, {});
    ASSERT_TRUE(instance.is_ok());
    auto parent = instance.unwrap_unchecked();
    auto device = vvk::LoadDevice(parent, state.expected_device, {});
    ASSERT_TRUE(device.is_ok());
    auto dispatch = device.unwrap_unchecked();
    EXPECT_EQ(parent.vkDestroySurfaceKHR, nullptr);
    EXPECT_EQ(parent.vkCreateDebugUtilsMessengerEXT, nullptr);
    EXPECT_EQ(dispatch.vkQueuePresentKHR, nullptr);
    EXPECT_EQ(dispatch.vkWaitSemaphoresKHR, nullptr);
    EXPECT_EQ(dispatch.vkCmdPipelineBarrier2, nullptr);
    EXPECT_EQ(dispatch.vkCmdWriteTimestamp2, nullptr);
    EXPECT_FALSE(state.queried("vkCmdWriteTimestamp2"));
    EXPECT_FALSE(state.queried("vkCmdWriteTimestamp2KHR"));
    EXPECT_FALSE(state.queried("vkWaitSemaphores"));
    EXPECT_FALSE(state.queried("vkCreateSwapchainKHR"));
    state.missing = "vkCreateInstance";
    auto failed   = vvk::LoadGlobal(InstanceResolver);
    ASSERT_TRUE(failed.is_err());
    auto error = failed.unwrap_err_unchecked();
    EXPECT_EQ(error.stage, vvk::DispatchStage::Global);
    EXPECT_TRUE(rstd::ffi::CStr::from_ptr(error.command).to_bytes() ==
                rstd::ffi::CStr::from_ptr("vkCreateInstance").to_bytes());
    state.missing     = "vkGetPhysicalDeviceProperties";
    auto bad_instance = vvk::LoadInstance(table, state.expected_instance, {});
    ASSERT_TRUE(bad_instance.is_err());
    EXPECT_EQ(bad_instance.unwrap_err_unchecked().stage, vvk::DispatchStage::Instance);
    state.missing   = "vkAllocateMemory";
    auto bad_device = vvk::LoadDevice(parent, state.expected_device, {});
    ASSERT_TRUE(bad_device.is_err());
    EXPECT_TRUE(rstd::ffi::CStr::from_ptr(bad_device.unwrap_err_unchecked().command).to_bytes() ==
                rstd::ffi::CStr::from_ptr("vkAllocateMemory").to_bytes());
}

TEST(Dispatch, CommandPoolReset) {
    state       = {};
    auto parent = Parent();
    auto loaded = vvk::LoadDevice(parent, state.expected_device, {});
    ASSERT_TRUE(loaded.is_ok());
    EXPECT_TRUE(state.queried("vkResetCommandPool"));
    auto dispatch = loaded.unwrap_unchecked();
    {
        vvk::CommandPool pool(Fake<VkCommandPool>(77), state.expected_device, dispatch);
        EXPECT_EQ(pool.Reset(), VK_SUCCESS);
        EXPECT_EQ(state.pool_reset_flags, 0u);
        state.create_result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        EXPECT_EQ(pool.Reset(VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT),
                  VK_ERROR_OUT_OF_DEVICE_MEMORY);
        EXPECT_EQ(state.pool_reset_flags, VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT);
        EXPECT_EQ(state.pool_resets, 2u);
    }
    EXPECT_EQ(state.pool_destroyed, 1u);
    state.missing = "vkResetCommandPool";
    auto failed   = vvk::LoadDevice(parent, state.expected_device, {});
    ASSERT_TRUE(failed.is_err());
    EXPECT_TRUE(rstd::ffi::CStr::from_ptr(failed.unwrap_err_unchecked().command).to_bytes() ==
                rstd::ffi::CStr::from_ptr("vkResetCommandPool").to_bytes());
}

TEST(Dispatch, VersionFeaturesAndLegalAliases) {
    state                                            = {};
    auto                                      parent = Parent();
    VkPhysicalDeviceTimelineSemaphoreFeatures timeline {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES
    };
    timeline.timelineSemaphore = VK_TRUE;
    VkPhysicalDeviceSynchronization2Features sync {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES
    };
    sync.synchronization2 = VK_TRUE;
    timeline.pNext        = &sync;
    VkDeviceCreateInfo info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    info.pNext = &timeline;
    auto caps  = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_3);
    ASSERT_TRUE(caps.is_ok());
    auto core = vvk::LoadDevice(parent, state.expected_device, caps.unwrap_unchecked());
    ASSERT_TRUE(core.is_ok());
    EXPECT_TRUE(state.queried("vkWaitSemaphores"));
    EXPECT_TRUE(state.queried("vkCmdPipelineBarrier2"));
    EXPECT_TRUE(state.queried("vkCmdWriteTimestamp2"));
    EXPECT_TRUE(state.queried("vkQueueSubmit2"));
    EXPECT_FALSE(state.queried("vkWaitSemaphoresKHR"));
    EXPECT_FALSE(state.queried("vkCmdPipelineBarrier2KHR"));
    EXPECT_FALSE(state.queried("vkCmdWriteTimestamp2KHR"));
    parent.capabilities.api_version = VK_API_VERSION_1_1;
    EXPECT_TRUE(
        vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_3).is_err());
    const char* names[]          = { VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME,
                                     VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME };
    info.enabledExtensionCount   = 2;
    info.ppEnabledExtensionNames = names;
    auto parsed = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_3);
    ASSERT_TRUE(parsed.is_ok());
    state.query_count = 0;
    auto extension    = vvk::LoadDevice(parent, state.expected_device, parsed.unwrap_unchecked());
    ASSERT_TRUE(extension.is_ok());
    EXPECT_TRUE(state.queried("vkWaitSemaphoresKHR"));
    EXPECT_TRUE(state.queried("vkCmdPipelineBarrier2KHR"));
    EXPECT_TRUE(state.queried("vkCmdWriteTimestamp2KHR"));
    EXPECT_TRUE(state.queried("vkQueueSubmit2KHR"));
    EXPECT_FALSE(state.queried("vkWaitSemaphores"));
    EXPECT_FALSE(state.queried("vkCmdPipelineBarrier2"));
    EXPECT_FALSE(state.queried("vkCmdWriteTimestamp2"));
    state.missing = "vkCmdWriteTimestamp2KHR";
    EXPECT_TRUE(vvk::LoadDevice(parent, state.expected_device, parsed.unwrap_unchecked()).is_err());
    state.missing = "vkWaitSemaphoresKHR";
    EXPECT_TRUE(vvk::LoadDevice(parent, state.expected_device, parsed.unwrap_unchecked()).is_err());
    info.pNext    = nullptr;
    auto disabled = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_3)
                        .unwrap_unchecked();
    EXPECT_FALSE(disabled.timeline_semaphore);
    EXPECT_FALSE(disabled.synchronization2);
    const char* swapchain        = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    info.enabledExtensionCount   = 1;
    info.ppEnabledExtensionNames = &swapchain;
    EXPECT_TRUE(
        vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_3).is_err());
    auto invalid        = disabled;
    invalid.api_version = VK_API_VERSION_1_3;
    EXPECT_TRUE(vvk::LoadDevice(parent, state.expected_device, invalid).is_err());
    invalid                    = disabled;
    invalid.timeline_extension = false;
    invalid.timeline_semaphore = true;
    EXPECT_TRUE(vvk::LoadDevice(parent, state.expected_device, invalid).is_err());
    VkApplicationInfo app;
    auto              instance_info = InstanceInfo(app);
    app.apiVersion                  = VK_API_VERSION_1_0;
    EXPECT_TRUE(vvk::ParseInstanceCapabilities(instance_info).is_err());
}

TEST(Dispatch, IndependentDevices) {
    state             = {};
    auto first_parent = Parent();
    auto first        = vvk::LoadDevice(first_parent, state.expected_device, {}).unwrap_unchecked();
    state.expected_instance = Fake<VkInstance>(2);
    state.expected_device   = Fake<VkDevice>(22);
    auto second_parent      = Parent();
    auto second = vvk::LoadDevice(second_parent, state.expected_device, {}).unwrap_unchecked();
    EXPECT_NE(first.vkDeviceWaitIdle, second.vkDeviceWaitIdle);
    EXPECT_EQ(first.vkDeviceWaitIdle(first.device), VK_SUCCESS);
    EXPECT_EQ(second.vkDeviceWaitIdle(second.device), VK_SUCCESS);
    EXPECT_EQ(first.vkDeviceWaitIdle(first.device), VK_SUCCESS);
    EXPECT_EQ(state.calls[0], 2u);
    EXPECT_EQ(state.calls[1], 1u);
}

TEST(Dispatch, CreationRollbackAndApiErrors) {
    state = {};
    vvk::HostAllocator    allocator(rstd::alloc::SharedAllocator {});
    const auto            callbacks = allocator.callbacks();
    auto                  global    = vvk::LoadGlobal(InstanceResolver).unwrap_unchecked();
    VkApplicationInfo     app;
    auto                  info = InstanceInfo(app);
    vvk::InstanceDispatch parent;
    vvk::Instance         instance;
    state.missing = "vkGetPhysicalDeviceProperties";
    auto failed   = vvk::Instance::Create(instance, global, info, parent);
    ASSERT_TRUE(failed.is_err());
    EXPECT_EQ(state.instance_destroyed, 1u);
    EXPECT_FALSE(bool(instance));
    EXPECT_EQ(parent.instance, VK_NULL_HANDLE);
    EXPECT_EQ(parent.vkDestroyInstance, nullptr);
    state.missing       = nullptr;
    state.create_result = VK_ERROR_OUT_OF_HOST_MEMORY;
    auto api_error      = vvk::Instance::Create(instance, global, info, parent);
    ASSERT_TRUE(api_error.is_err());
    EXPECT_EQ(api_error.unwrap_err_unchecked().api_result, VK_ERROR_OUT_OF_HOST_MEMORY);
    EXPECT_EQ(state.instance_destroyed, 1u);
    state.create_result          = VK_SUCCESS;
    const char* portability      = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
    info.enabledExtensionCount   = 1;
    info.ppEnabledExtensionNames = &portability;
    ASSERT_TRUE(vvk::Instance::Create(instance, global, info, parent).is_ok());
    EXPECT_TRUE((state.instance_flags & VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR) != 0);
    vvk::DeviceDispatch table;
    vvk::Device         device;
    VkDeviceCreateInfo  device_info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    state.expected_allocator = &callbacks;
    state.missing            = "vkCreateBuffer";
    auto device_failed       = vvk::Device::Create(
        device, Fake<VkPhysicalDevice>(3), parent, device_info, table, &callbacks);
    ASSERT_TRUE(device_failed.is_err());
    EXPECT_EQ(state.device_destroyed, 1u);
    EXPECT_FALSE(bool(device));
    EXPECT_EQ(table.device, VK_NULL_HANDLE);
    EXPECT_EQ(table.vkDestroyDevice, nullptr);
    state.missing       = nullptr;
    state.create_result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    auto device_api     = vvk::Device::Create(
        device, Fake<VkPhysicalDevice>(3), parent, device_info, table, &callbacks);
    ASSERT_TRUE(device_api.is_err());
    EXPECT_EQ(device_api.unwrap_err_unchecked().api_result, VK_ERROR_OUT_OF_DEVICE_MEMORY);
    EXPECT_EQ(state.device_destroyed, 1u);
    state.create_result = VK_SUCCESS;
    ASSERT_TRUE(vvk::Device::Create(
                    device, Fake<VkPhysicalDevice>(3), parent, device_info, table, &callbacks)
                    .is_ok());
    EXPECT_TRUE(vvk::Device::Create(
                    device, Fake<VkPhysicalDevice>(3), parent, device_info, table, &callbacks)
                    .is_err());
    device.reset();
    state.expected_allocator = nullptr;
    instance.reset();
    EXPECT_EQ(state.device_destroyed, 2u);
    EXPECT_EQ(state.instance_destroyed, 2u);
}

TEST(Dispatch, MalformedResolverPreservesUnownedHandles) {
    state                        = {};
    auto                  global = vvk::LoadGlobal(InstanceResolver).unwrap_unchecked();
    auto                  parent = Parent();
    VkApplicationInfo     app;
    auto                  info = InstanceInfo(app);
    vvk::Instance         instance;
    vvk::InstanceDispatch table;
    state.missing = "vkDestroyInstance";
    auto failed   = vvk::Instance::Create(instance, global, info, table);
    ASSERT_TRUE(failed.is_err());
    auto error = failed.unwrap_err_unchecked();
    EXPECT_EQ(error.unowned_instance, state.expected_instance);
    EXPECT_EQ(state.instance_destroyed, 0u);
    DestroyInstance(error.unowned_instance, nullptr);
    state.missing = "vkDestroyDevice";
    VkDeviceCreateInfo  device_info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    vvk::Device         device;
    vvk::DeviceDispatch device_table;
    auto                failed_device =
        vvk::Device::Create(device, Fake<VkPhysicalDevice>(3), parent, device_info, device_table);
    ASSERT_TRUE(failed_device.is_err());
    auto device_error = failed_device.unwrap_err_unchecked();
    EXPECT_EQ(device_error.unowned_device, state.expected_device);
    EXPECT_EQ(state.device_destroyed, 0u);
    DestroyDevice(device_error.unowned_device, nullptr);
}

TEST(Dispatch, ConsumerFactoriesAndMemoryValidation) {
    state       = {};
    auto parent = Parent();
    auto device = vvk::LoadDevice(parent, state.expected_device, {}).unwrap_unchecked();
    auto memory = vvk::MemoryDispatch::FromDispatch(parent, device);
    EXPECT_TRUE(memory.valid());
    EXPECT_EQ(memory.properties, parent.vkGetPhysicalDeviceProperties);
    auto descriptors = vvk::DescriptorDeviceDispatch::FromDispatch(device);
    EXPECT_TRUE(descriptors.valid());
    auto timeline = vvk::TimelineSemaphoreDeviceDispatch::FromDispatch(device);
    EXPECT_FALSE(timeline.valid());
    auto broken     = device;
    broken.instance = Fake<VkInstance>(9);
    EXPECT_TRUE(vvk::MemoryAllocator::Create(Fake<VkPhysicalDevice>(3), parent, broken).is_err());
}

TEST(Loader, MissingLibraryAndInjectedMove) {
    state        = {};
    auto missing = vvk::VulkanLoader::Open(
        rstd::ffi::CStr::from_ptr("/vvk-nonexistent-directory/libvulkan.so.1"));
    ASSERT_TRUE(missing.is_err());
    auto error = missing.unwrap_err_unchecked();
    EXPECT_EQ(error.kind, vvk::LoaderErrorKind::OpenLibrary);
    EXPECT_FALSE(error.message.is_empty());
    if (rstd::env::var_os("VVK_TEST_EXPECT_NO_LOADER"_str).is_some()) {
        auto system = vvk::VulkanLoader::Open();
        ASSERT_TRUE(system.is_err());
        EXPECT_EQ(system.unwrap_err_unchecked().kind, vvk::LoaderErrorKind::OpenLibrary);
    }
    EXPECT_TRUE(vvk::VulkanLoader::FromResolver(nullptr).is_err());
    auto loaded = vvk::VulkanLoader::FromResolver(InstanceResolver);
    ASSERT_TRUE(loaded.is_ok());
    auto  original = rstd::move(loaded).unwrap_unchecked();
    auto* table    = &original.global();
    auto  moved    = rstd::move(original);
    EXPECT_EQ(&moved.global(), table);
    EXPECT_EQ(table->vkGetInstanceProcAddr, InstanceResolver);
}

#if defined(_WIN32)
TEST(Loader, WindowsLibraryPathAndMissingSymbol) {
    auto invalid = vvk::VulkanLoader::Open(rstd::ffi::CStr::from_ptr("\xff"));
    ASSERT_TRUE(invalid.is_err());
    EXPECT_EQ(invalid.unwrap_err().kind, vvk::LoaderErrorKind::OpenLibrary);
    auto system = vvk::VulkanLoader::Open(rstd::ffi::CStr::from_ptr("kernel32.dll"));
    ASSERT_TRUE(system.is_err());
    auto error = rstd::move(system).unwrap_err_unchecked();
    EXPECT_EQ(error.kind, vvk::LoaderErrorKind::RootSymbol);
    EXPECT_FALSE(error.message.is_empty());
}
#endif

TEST(Dispatch, ImageFormatListCapability) {
    vvk::InstanceCapabilities parent;
    VkDeviceCreateInfo        info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    auto                      parse = [&](unsigned physical) {
        return vvk::ParseDeviceCapabilities(info, parent, physical).unwrap_unchecked();
    };
    EXPECT_FALSE(parse(VK_API_VERSION_1_2).image_format_list);
    parent.api_version = VK_API_VERSION_1_2;
    EXPECT_TRUE(parse(VK_API_VERSION_1_2).image_format_list);
    EXPECT_FALSE(parse(VK_API_VERSION_1_1).image_format_list);
    parent.api_version           = VK_API_VERSION_1_1;
    const char* extension        = VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME;
    info.enabledExtensionCount   = 1;
    info.ppEnabledExtensionNames = &extension;
    EXPECT_TRUE(parse(VK_API_VERSION_1_1).image_format_list);
}

TEST(Dispatch, BufferAddressFeaturesAndAliases) {
    for (unsigned mode = 0; mode < 3; ++mode) {
        state                           = {};
        auto parent                     = Parent();
        parent.capabilities.api_version = mode == 1 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_2;
        VkDeviceCreateInfo                          info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
        VkPhysicalDeviceBufferDeviceAddressFeatures feature {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES
        };
        feature.bufferDeviceAddress = mode != 2;
        info.pNext                  = &feature;
        const char* extension       = VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME;
        if (mode == 1) {
            info.enabledExtensionCount   = 1;
            info.ppEnabledExtensionNames = &extension;
        }
        auto parsed = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_2);
        ASSERT_TRUE(parsed.is_ok());
        auto caps = parsed.unwrap_unchecked();
        EXPECT_EQ(caps.buffer_device_address, mode != 2);
        auto loaded = vvk::LoadDevice(parent, state.expected_device, caps);
        ASSERT_TRUE(loaded.is_ok());
        EXPECT_EQ(state.queried("vkGetBufferDeviceAddress"), mode == 0);
        EXPECT_EQ(state.queried("vkGetBufferDeviceAddressKHR"), mode == 1);
        EXPECT_FALSE(state.queried("vkGetBufferDeviceAddressEXT"));
        if (mode != 2) {
            state.missing = mode == 0 ? "vkGetBufferDeviceAddress" : "vkGetBufferDeviceAddressKHR";
            auto missing  = vvk::LoadDevice(parent, state.expected_device, caps);
            ASSERT_TRUE(missing.is_err());
            EXPECT_EQ(missing.unwrap_err_unchecked().kind, vvk::DispatchErrorKind::MissingCommand);
            vvk::Device         owner;
            vvk::DeviceDispatch table;
            auto                created =
                vvk::Device::Create(owner, Fake<VkPhysicalDevice>(3), parent, info, table);
            EXPECT_TRUE(created.is_err());
            EXPECT_EQ(state.device_destroyed, 1u);
        }
    }
    VkDeviceCreateInfo               info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkPhysicalDeviceVulkan12Features feature {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES
    };
    feature.bufferDeviceAddress = VK_TRUE;
    info.pNext                  = &feature;
    vvk::InstanceCapabilities parent { .api_version = VK_API_VERSION_1_2 };
    EXPECT_TRUE(vvk::ParseDeviceCapabilities(info, parent, VK_API_VERSION_1_2)
                    .unwrap_unchecked()
                    .buffer_device_address);
    EXPECT_TRUE(vvk::ParseDeviceCapabilities(info, parent, VK_API_VERSION_1_1).is_err());
    VkDeviceGroupDeviceCreateInfo group { VK_STRUCTURE_TYPE_DEVICE_GROUP_DEVICE_CREATE_INFO };
    group.physicalDeviceCount = 2;
    feature.pNext             = &group;
    EXPECT_TRUE(vvk::ParseDeviceCapabilities(info, parent, VK_API_VERSION_1_2).is_err());
    VkPhysicalDeviceBufferDeviceAddressFeatures duplicate {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES
    };
    feature.pNext = &duplicate;
    EXPECT_TRUE(vvk::ParseDeviceCapabilities(info, parent, VK_API_VERSION_1_2).is_err());
}

TEST(Dispatch, BufferAddressExtensionDoesNotEnableFeature) {
    state                           = {};
    auto parent                     = Parent();
    parent.capabilities.api_version = VK_API_VERSION_1_1;
    VkDeviceCreateInfo info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    const char*        extension = VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME;
    info.enabledExtensionCount   = 1;
    info.ppEnabledExtensionNames = &extension;
    auto parsed = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_1);
    ASSERT_TRUE(parsed.is_ok());
    auto caps = parsed.unwrap_unchecked();
    EXPECT_FALSE(caps.buffer_device_address);
    EXPECT_TRUE(vvk::LoadDevice(parent, state.expected_device, caps).is_ok());
    EXPECT_FALSE(state.queried("vkGetBufferDeviceAddressKHR"));
    VkPhysicalDeviceBufferDeviceAddressFeaturesEXT old {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES_EXT
    };
    old.bufferDeviceAddress = VK_TRUE;
    extension               = VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME;
    info.pNext              = &old;
    EXPECT_FALSE(vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_1)
                     .unwrap_unchecked()
                     .buffer_device_address);
}

TEST(Dispatch, ModernComputeFeaturesAndConditionalCommands) {
    state                           = {};
    auto parent                     = Parent();
    parent.capabilities.api_version = VK_API_VERSION_1_4;
    VkPhysicalDeviceFeatures2 basic { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    basic.features.shaderInt64 = VK_TRUE;
    VkPhysicalDeviceVulkan12Features twelve {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES
    };
    twelve.vulkanMemoryModel            = VK_TRUE;
    twelve.vulkanMemoryModelDeviceScope = VK_TRUE;
    VkPhysicalDeviceVulkan13Features thirteen {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES
    };
    thirteen.subgroupSizeControl  = VK_TRUE;
    thirteen.computeFullSubgroups = VK_TRUE;
    thirteen.synchronization2     = VK_TRUE;
    VkPhysicalDeviceShaderObjectFeaturesEXT shader {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT
    };
    shader.shaderObject = VK_TRUE;
    VkPhysicalDeviceDescriptorHeapFeaturesEXT heap {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT
    };
    heap.descriptorHeap        = VK_TRUE;
    basic.pNext                = &twelve;
    twelve.pNext               = &thirteen;
    thirteen.pNext             = &shader;
    shader.pNext               = &heap;
    const char*        names[] = { VK_EXT_SHADER_OBJECT_EXTENSION_NAME,
                                   VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME };
    VkDeviceCreateInfo info { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    info.pNext = &basic;
    EXPECT_TRUE(
        vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_4).is_err());
    info.enabledExtensionCount   = 2;
    info.ppEnabledExtensionNames = names;
    auto parsed = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_4);
    ASSERT_TRUE(parsed.is_ok());
    auto caps = parsed.unwrap_unchecked();
    EXPECT_TRUE(caps.shader_int64);
    EXPECT_TRUE(caps.vulkan_memory_model);
    EXPECT_TRUE(caps.vulkan_memory_model_device_scope);
    EXPECT_TRUE(caps.subgroup_size_control);
    EXPECT_TRUE(caps.compute_full_subgroups);
    EXPECT_TRUE(caps.shader_object);
    EXPECT_TRUE(caps.descriptor_heap);
    auto loaded = vvk::LoadDevice(parent, state.expected_device, caps);
    ASSERT_TRUE(loaded.is_ok());
    EXPECT_TRUE(state.queried("vkCreateShadersEXT"));
    EXPECT_TRUE(state.queried("vkDestroyShaderEXT"));
    EXPECT_TRUE(state.queried("vkCmdBindShadersEXT"));
    EXPECT_TRUE(state.queried("vkCmdPushDataEXT"));
    const char* commands[] = { "vkCreateShadersEXT",       "vkDestroyShaderEXT",
                               "vkCmdBindShadersEXT",      "vkCmdPushDataEXT",
                               "vkCmdBindResourceHeapEXT", "vkWriteResourceDescriptorsEXT",
                               "vkQueueSubmit2",           "vkCmdWriteTimestamp2" };
    for (auto missing : commands) {
        state.missing = missing;
        auto failed   = vvk::LoadDevice(parent, state.expected_device, caps);
        ASSERT_TRUE(failed.is_err());
        EXPECT_EQ(failed.unwrap_err_unchecked().kind, vvk::DispatchErrorKind::MissingCommand);
        EXPECT_TRUE(rstd::ffi::CStr::from_ptr(failed.unwrap_err_unchecked().command).to_bytes() ==
                    rstd::ffi::CStr::from_ptr(missing).to_bytes());
    }
    state.missing     = nullptr;
    state.query_count = 0;
    info.pNext        = nullptr;
    auto disabled     = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_4)
                            .unwrap_unchecked();
    auto no_features  = vvk::LoadDevice(parent, state.expected_device, disabled);
    ASSERT_TRUE(no_features.is_ok());
    EXPECT_FALSE(state.queried("vkCreateShadersEXT"));
    EXPECT_FALSE(state.queried("vkCmdPushDataEXT"));
    EXPECT_FALSE(state.queried("vkCmdBindResourceHeapEXT"));
    EXPECT_FALSE(state.queried("vkWriteResourceDescriptorsEXT"));
    EXPECT_EQ(no_features.unwrap_unchecked().vkQueueSubmit2, nullptr);
    VkPhysicalDeviceFeatures plain {};
    plain.shaderInt64     = VK_TRUE;
    info.pEnabledFeatures = &plain;
    EXPECT_TRUE(vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_4)
                    .unwrap_unchecked()
                    .shader_int64);
    VkPhysicalDeviceVulkanMemoryModelFeatures model {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES
    };
    model.vulkanMemoryModel = VK_TRUE;
    VkPhysicalDeviceSubgroupSizeControlFeatures subgroups {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES
    };
    subgroups.subgroupSizeControl  = VK_TRUE;
    subgroups.computeFullSubgroups = VK_TRUE;
    model.pNext                    = &subgroups;
    info.pNext                     = &model;
    auto separate = vvk::ParseDeviceCapabilities(info, parent.capabilities, VK_API_VERSION_1_4)
                        .unwrap_unchecked();
    EXPECT_TRUE(separate.vulkan_memory_model);
    EXPECT_TRUE(separate.subgroup_size_control);
    EXPECT_TRUE(separate.compute_full_subgroups);
}

TEST(Dispatch, ShaderOwnershipAndComputeWrappers) {
    state                          = {};
    auto                    parent = Parent();
    vvk::DeviceCapabilities caps;
    caps.shader_object = caps.shader_object_extension = true;
    caps.descriptor_heap = caps.descriptor_heap_extension = true;
    caps.synchronization2                                 = true;
    caps.api_version                                      = VK_API_VERSION_1_3;
    auto        dispatch = vvk::LoadDevice(parent, state.expected_device, caps).unwrap_unchecked();
    vvk::Device device(state.expected_device, dispatch, vvk::borrowed_handle);
    vvk::ShaderEXT        shader;
    VkShaderCreateInfoEXT info { VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT };
    EXPECT_EQ(device.CreateShaderEXT(info, shader), VK_SUCCESS);
    vvk::CommandBuffer command(Fake<VkCommandBuffer>(44), dispatch);
    EXPECT_EQ(command.BindShaderEXT(VK_SHADER_STAGE_COMPUTE_BIT, *shader), VK_SUCCESS);
    VkPushDataInfoEXT push { VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT };
    push.data.size = 32;
    EXPECT_EQ(command.PushDataEXT(push), VK_SUCCESS);
    VkBindHeapInfoEXT heap_info { VK_STRUCTURE_TYPE_BIND_HEAP_INFO_EXT };
    EXPECT_EQ(command.BindResourceHeapEXT(heap_info), VK_SUCCESS);
    VkResourceDescriptorInfoEXT descriptor { VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT };
    VkHostAddressRangeEXT       destination {};
    EXPECT_EQ(device.WriteResourceDescriptorsEXT(
                  slice<VkResourceDescriptorInfoEXT>::from_raw_parts(&descriptor, usize(1)),
                  slice<VkHostAddressRangeEXT>::from_raw_parts(&destination, usize(1))),
              VK_SUCCESS);
    EXPECT_EQ(state.heap_bound, 1u);
    EXPECT_EQ(state.descriptors_written, 1u);
    vvk::Queue    queue(Fake<VkQueue>(55), dispatch);
    VkSubmitInfo2 submit { VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
    EXPECT_EQ(queue.Submit2(submit), VK_SUCCESS);
    EXPECT_EQ(
        command.WriteTimestamp2(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, Fake<VkQueryPool>(66), 1),
        VK_SUCCESS);
    EXPECT_EQ(state.timestamps, 1u);
    EXPECT_EQ(state.shader_bound, 1u);
    EXPECT_EQ(state.push_data, 1u);
    EXPECT_EQ(state.submit2, 1u);
    vvk::ShaderEXT moved = rstd::move(shader);
    EXPECT_FALSE(static_cast<bool>(shader));
    moved.reset();
    EXPECT_EQ(state.shader_destroyed, 1u);
    state.create_result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    EXPECT_EQ(device.CreateShaderEXT(info, shader), VK_ERROR_OUT_OF_DEVICE_MEMORY);
    EXPECT_TRUE(static_cast<bool>(shader));
    shader.reset();
    EXPECT_EQ(state.shader_destroyed, 2u);
    dispatch.capabilities.shader_object    = false;
    dispatch.capabilities.descriptor_heap  = false;
    dispatch.capabilities.synchronization2 = false;
    EXPECT_EQ(device.CreateShaderEXT(info, shader), VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(command.BindShaderEXT(VK_SHADER_STAGE_COMPUTE_BIT, Fake<VkShaderEXT>(33)),
              VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(command.PushDataEXT(push), VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(command.BindResourceHeapEXT(heap_info), VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(device.WriteResourceDescriptorsEXT({}, {}), VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(queue.Submit2(submit), VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(
        command.WriteTimestamp2(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, Fake<VkQueryPool>(66), 1),
        VK_ERROR_FEATURE_NOT_PRESENT);
    EXPECT_EQ(state.timestamps, 1u);
}
