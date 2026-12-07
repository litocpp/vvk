#include <vulkan/vk_platform.h>
#include <rstd/test/gtest.hpp>
import rstd;
import vvk;

using namespace rstd::prelude;
using namespace vvk;

namespace
{
struct State {
    unsigned         creates {}, allocates {}, destroys {}, updates {};
    VkResult         create_error { VK_SUCCESS }, allocate_error { VK_SUCCESS };
    VkDescriptorPool live[16] {};
    uint32_t         max_sets {}, sizes {}, storage {}, uniform {};
} state;

template<class Handle>
auto fake(uintptr_t id) -> Handle {
    return reinterpret_cast<Handle>(id);
}

auto VKAPI_CALL create_pool(VkDevice, const VkDescriptorPoolCreateInfo*     info,
                            const VkAllocationCallbacks*, VkDescriptorPool* pool) -> VkResult {
    EXPECT_EQ(info->sType, VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    EXPECT_EQ(info->flags, 0u);
    ++state.creates;
    if (state.creates >= 16) return VK_ERROR_OUT_OF_HOST_MEMORY;
    if (state.create_error != VK_SUCCESS) return state.create_error;
    state.max_sets = info->maxSets;
    state.sizes    = info->poolSizeCount;
    state.storage = state.uniform = 0;
    for (uint32_t i = 0; i < info->poolSizeCount; ++i) {
        const auto& size = info->pPoolSizes[i];
        if (size.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) state.storage += size.descriptorCount;
        if (size.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) state.uniform += size.descriptorCount;
    }
    auto& live = state.live[state.creates];
    live       = fake<VkDescriptorPool>(100 + state.creates);
    *pool      = live;
    return VK_SUCCESS;
}

void VKAPI_CALL destroy_pool(VkDevice, VkDescriptorPool pool, const VkAllocationCallbacks*) {
    for (auto& live : state.live) {
        if (live != pool) continue;
        live = {};
        ++state.destroys;
        return;
    }
    EXPECT_TRUE(false);
}

auto VKAPI_CALL allocate_sets(VkDevice, const VkDescriptorSetAllocateInfo* info,
                              VkDescriptorSet* out) -> VkResult {
    EXPECT_EQ(info->sType, VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    EXPECT_EQ(info->descriptorSetCount, 1u);
    EXPECT_NE(*info->pSetLayouts, VK_NULL_HANDLE);
    bool live = false;
    for (const auto& pool : state.live)
        if (pool == info->descriptorPool) live = true;
    EXPECT_TRUE(live);
    ++state.allocates;
    const auto result    = state.allocate_error;
    state.allocate_error = VK_SUCCESS;
    if (result == VK_SUCCESS) *out = fake<VkDescriptorSet>(200 + state.allocates);
    return result;
}

void VKAPI_CALL update_sets(VkDevice, uint32_t count, const VkWriteDescriptorSet*, uint32_t,
                            const VkCopyDescriptorSet*) {
    state.updates += count;
}

constexpr DescriptorDeviceDispatch dispatch {
    create_pool, destroy_pool, allocate_sets, update_sets
};
const auto                     device = fake<VkDevice>(1);
const DescriptorSetKey         key { fake<VkDescriptorSetLayout>(2), 3, 4 };
constexpr VkDescriptorPoolSize storage[] { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 } };
constexpr auto                 demand = DescriptorPoolDemand {
    4,
    slice<VkDescriptorPoolSize>::from_raw_parts(storage, usize(1)),
};
} // namespace

TEST(DescriptorRecycler, ReusesRetiredSetsWithoutAliasingCheckedOutBatches) {
    state = {};
    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts { 10, 20 };
    auto                       a = recycler.acquire(device, dispatch, demand);
    auto                       b = recycler.acquire(device, dispatch, demand);
    VkDescriptorSet            one {}, two {}, parallel {};
    ASSERT_EQ(a.allocate(key, one, counts), VK_SUCCESS);
    ASSERT_EQ(a.allocate(key, two, counts), VK_SUCCESS);
    ASSERT_EQ(b.allocate(key, parallel, counts), VK_SUCCESS);
    EXPECT_NE(one, two);
    EXPECT_NE(one, parallel);
    EXPECT_NE(two, parallel);
    EXPECT_EQ(counts.pools, 12u);
    EXPECT_EQ(counts.sets, 23u);
    recycler.release(rstd::move(a), true);

    auto            next = recycler.acquire(device, dispatch, demand);
    VkDescriptorSet out {};
    ASSERT_EQ(next.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, one);
    ASSERT_EQ(next.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, two);
    EXPECT_EQ(counts.pools, 12u);
    EXPECT_EQ(counts.sets, 23u);
    EXPECT_EQ(state.allocates, 3u);
}

TEST(DescriptorRecycler, KeysIncludeLayoutIdentityGenerationAndWriteMask) {
    state = {};
    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts;
    VkDescriptorSet            one {}, two {}, three {}, four {}, out {};
    auto                       a = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(a.allocate(key, one, counts), VK_SUCCESS);
    recycler.release(rstd::move(a), true);

    auto                   b = recycler.acquire(device, dispatch, demand);
    const DescriptorSetKey new_generation { key.layout, key.index, key.generation + 1 };
    const DescriptorSetKey new_index { key.layout, key.index + 1, key.generation };
    const DescriptorSetKey sparse { key.layout, key.index, key.generation, 0x12 };
    ASSERT_EQ(b.allocate(new_generation, two, counts), VK_SUCCESS);
    ASSERT_EQ(b.allocate(new_index, three, counts), VK_SUCCESS);
    ASSERT_EQ(b.allocate(sparse, four, counts), VK_SUCCESS);
    EXPECT_NE(one, two);
    EXPECT_NE(one, three);
    EXPECT_NE(two, three);
    EXPECT_NE(one, four);
    recycler.release(rstd::move(b), true);

    auto c = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(c.allocate(new_generation, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, two);
    ASSERT_EQ(c.allocate(new_index, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, three);
    ASSERT_EQ(c.allocate(sparse, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, four);
    EXPECT_EQ(counts.pools, 1u);
    EXPECT_EQ(counts.sets, 4u);
}

TEST(DescriptorRecycler, OwnsDemandAndMatchesCapacityByType) {
    state = {};
    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts;
    VkDescriptorPoolSize       sizes[] {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 5 },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 },
    };
    auto a = recycler.acquire(
        device, dispatch, { 8, slice<VkDescriptorPoolSize>::from_raw_parts(sizes, usize(3)) });
    sizes[0].descriptorCount = 999;
    VkDescriptorSet first {}, out {};
    ASSERT_EQ(a.allocate(key, first, counts), VK_SUCCESS);
    EXPECT_EQ(state.max_sets, 8u);
    EXPECT_EQ(state.storage, 4u);
    EXPECT_EQ(state.uniform, 5u);
    recycler.release(rstd::move(a), true);

    auto fits = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(fits.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, first);
    recycler.release(rstd::move(fits), true);

    const VkDescriptorPoolSize too_much[] {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 },
    };
    auto larger = recycler.acquire(
        device, dispatch, { 4, slice<VkDescriptorPoolSize>::from_raw_parts(too_much, usize(2)) });
    ASSERT_EQ(larger.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_NE(out, first);
    EXPECT_EQ(state.storage, 5u);

    const VkDescriptorPoolSize missing { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1 };
    auto                       other = recycler.acquire(
        device, dispatch, { 4, slice<VkDescriptorPoolSize>::from_raw_parts(&missing, usize(1)) });
    ASSERT_EQ(other.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_NE(out, first);

    auto more_sets = recycler.acquire(device, dispatch, { 9, demand.sizes });
    ASSERT_EQ(more_sets.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_NE(out, first);
    EXPECT_EQ(state.max_sets, 9u);
    EXPECT_EQ(counts.pools, 4u);
}

TEST(DescriptorRecycler, ClearAndNonReusableReleaseDoNotRepublishPools) {
    state = {};
    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts;
    VkDescriptorSet            out {};
    auto                       idle   = recycler.acquire(device, dispatch, demand);
    auto                       active = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(idle.allocate(key, out, counts), VK_SUCCESS);
    ASSERT_EQ(active.allocate(key, out, counts), VK_SUCCESS);
    recycler.release(rstd::move(idle), true);
    recycler.clear();
    EXPECT_EQ(state.destroys, 1u);
    recycler.release(rstd::move(active), true);
    EXPECT_EQ(state.destroys, 2u);

    auto discarded = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(discarded.allocate(key, out, counts), VK_SUCCESS);
    recycler.release(rstd::move(discarded), false);
    EXPECT_EQ(state.destroys, 3u);
    auto fresh = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(fresh.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_EQ(counts.pools, 4u);
    EXPECT_EQ(counts.sets, 4u);
}

TEST(DescriptorRecycler, PreservesSetsAcrossGrowthAndBoundsRetiredPools) {
    state = {};
    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts;
    VkDescriptorSet            oldest {}, second {}, third {}, out {};
    auto                       batch = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(batch.allocate(key, oldest, counts), VK_SUCCESS);
    state.allocate_error = VK_ERROR_OUT_OF_POOL_MEMORY;
    ASSERT_EQ(batch.allocate(key, second, counts), VK_SUCCESS);
    state.allocate_error = VK_ERROR_FRAGMENTED_POOL;
    ASSERT_EQ(batch.allocate(key, third, counts), VK_SUCCESS);
    EXPECT_EQ(state.destroys, 0u);

    state.allocate_error = VK_ERROR_DEVICE_LOST;
    EXPECT_EQ(batch.allocate(key, out, counts), VK_ERROR_DEVICE_LOST);
    EXPECT_EQ(out, VK_NULL_HANDLE);
    EXPECT_EQ(counts.pools, 3u);
    EXPECT_EQ(counts.sets, 3u);
    recycler.release(rstd::move(batch), true);
    EXPECT_EQ(state.destroys, 1u);

    auto next = recycler.acquire(device, dispatch, demand);
    ASSERT_EQ(next.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, second);
    ASSERT_EQ(next.allocate(key, out, counts), VK_SUCCESS);
    EXPECT_EQ(out, third);
    EXPECT_EQ(counts.pools, 3u);
    EXPECT_EQ(counts.sets, 3u);
}

TEST(DescriptorRecycler, BoundsIdleBatchesAndPropagatesCreateFailures) {
    state = {};
    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts;
    VkDescriptorSet            out {};
    DescriptorBatch            active[4];
    for (auto& batch : active) {
        batch = recycler.acquire(device, dispatch, demand);
        ASSERT_EQ(batch.allocate(key, out, counts), VK_SUCCESS);
    }
    for (auto& batch : active) recycler.release(rstd::move(batch), true);
    EXPECT_EQ(state.destroys, 1u);
    recycler.clear();
    EXPECT_EQ(state.destroys, 4u);

    state.create_error = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    auto failed        = recycler.acquire(device, dispatch, demand);
    EXPECT_EQ(failed.allocate(key, out, counts), VK_ERROR_OUT_OF_DEVICE_MEMORY);
    EXPECT_EQ(counts.pools, 4u);
    EXPECT_EQ(counts.sets, 4u);
}

TEST(DescriptorLeaseAllocator, LeasesSurviveGrowthAndClear) {
    state = {};
    DescriptorLeaseAllocator allocator;
    auto                     first = allocator.allocate(device, dispatch, demand, key.layout);
    ASSERT_TRUE(first.allocated());

    DescriptorRecycler         recycler;
    DescriptorAllocationCounts counts;
    auto                       batch = recycler.acquire(device, dispatch, demand);
    VkDescriptorSet            transient {};
    ASSERT_EQ(batch.allocate(key, transient, counts), VK_SUCCESS);
    EXPECT_NE(transient, first.lease.handle);
    recycler.release(rstd::move(batch), true);
    recycler.clear();
    EXPECT_EQ(state.destroys, 1u);

    state.allocate_error = VK_ERROR_FRAGMENTED_POOL;
    auto second          = allocator.allocate(device, dispatch, demand, key.layout);
    ASSERT_TRUE(second.allocated());
    EXPECT_NE(first.lease.handle, second.lease.handle);
    EXPECT_NE((*first.lease.owner)->pool(), (*second.lease.owner)->pool());
    allocator.clear();
    EXPECT_EQ(state.destroys, 1u);

    DescriptorUpdateBatch        writes;
    const VkDescriptorBufferInfo buffer { fake<VkBuffer>(3), 0, 16 };
    EXPECT_TRUE(
        writes.WriteBuffer(first.lease.clone(),
                           0,
                           VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                           slice<VkDescriptorBufferInfo>::from_raw_parts(&buffer, usize(1))));
    first.lease  = {};
    second.lease = {};
    EXPECT_EQ(state.destroys, 2u);
    EXPECT_TRUE(writes.Commit().committed());
    EXPECT_EQ(state.updates, 1u);
}

TEST(DescriptorLeaseAllocator, GrowsOnlyForPoolErrorsAndPreservesNativeFailure) {
    state = {};
    DescriptorLeaseAllocator allocator;
    auto                     first = allocator.allocate(device, dispatch, demand, key.layout);
    ASSERT_TRUE(first.allocated());
    state.allocate_error = VK_ERROR_DEVICE_LOST;
    auto failed          = allocator.allocate(device, dispatch, demand, key.layout);
    EXPECT_EQ(failed.api_result, VK_ERROR_DEVICE_LOST);
    EXPECT_EQ(state.creates, 1u);

    state.allocate_error = VK_ERROR_OUT_OF_POOL_MEMORY;
    state.create_error   = VK_ERROR_OUT_OF_HOST_MEMORY;
    failed               = allocator.allocate(device, dispatch, demand, key.layout);
    EXPECT_EQ(failed.api_result, VK_ERROR_OUT_OF_HOST_MEMORY);
    EXPECT_EQ(state.creates, 2u);
    EXPECT_EQ(state.destroys, 0u);

    state.create_error = VK_SUCCESS;
    auto recovered     = allocator.allocate(device, dispatch, demand, key.layout);
    ASSERT_TRUE(recovered.allocated());
    EXPECT_EQ(state.creates, 2u);
}
