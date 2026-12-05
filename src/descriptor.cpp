module vvk;

import rstd;
import :descriptor;

using namespace rstd::prelude;
using rstd::uint32_t;
using rstd::uint64_t;

namespace
{
auto allocation_available(vvk::DescriptorDeviceDispatch dispatch) -> bool {
    return dispatch.create_pool && dispatch.destroy_pool && dispatch.allocate_sets;
}

auto same_allocator(vvk::DescriptorDeviceDispatch a, vvk::DescriptorDeviceDispatch b) -> bool {
    return a.create_pool == b.create_pool && a.destroy_pool == b.destroy_pool &&
           a.allocate_sets == b.allocate_sets;
}

auto pool_exhausted(VkResult result) -> bool {
    return result == VK_ERROR_OUT_OF_POOL_MEMORY || result == VK_ERROR_FRAGMENTED_POOL;
}

auto create_descriptor_pool(VkDevice device, PFN_vkCreateDescriptorPool create,
                            vvk::DescriptorPoolDemand demand, VkDescriptorPool& pool) -> VkResult {
    if (! device || ! create || ! demand.sets) return VK_ERROR_INITIALIZATION_FAILED;
    const VkDescriptorPoolCreateInfo info {
        .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets       = demand.sets,
        .poolSizeCount = rstd::as_cast<uint32_t>(demand.sizes.len()),
        .pPoolSizes    = demand.sizes.is_empty() ? nullptr : demand.sizes.as_raw_ptr(),
    };
    const auto result = create(device, &info, nullptr, &pool);
    return result == VK_SUCCESS && ! pool ? VK_ERROR_INITIALIZATION_FAILED : result;
}

auto allocate_descriptor_set(VkDevice device, PFN_vkAllocateDescriptorSets allocate,
                             VkDescriptorPool pool, VkDescriptorSetLayout layout,
                             VkDescriptorSet& set) -> VkResult {
    if (! layout || ! pool || ! allocate) return VK_ERROR_INITIALIZATION_FAILED;
    const VkDescriptorSetAllocateInfo info {
        .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool     = pool,
        .descriptorSetCount = 1,
        .pSetLayouts        = &layout,
    };
    const auto result = allocate(device, &info, &set);
    return result == VK_SUCCESS && ! set ? VK_ERROR_INITIALIZATION_FAILED : result;
}

auto descriptor_count(slice<VkDescriptorPoolSize> sizes, VkDescriptorType type) -> uint64_t {
    uint64_t count {};
    for (const auto& size : sizes)
        if (size.type == type) count += size.descriptorCount;
    return count;
}
} // namespace

namespace vvk
{
auto DescriptorArenaGeneration::Create(VkDevice device, uint32_t max_sets,
                                       slice<VkDescriptorPoolSize> sizes,
                                       DescriptorDeviceDispatch    dispatch)
    -> DescriptorArenaCreateResult {
    if (sizes.is_empty() || ! dispatch.valid())
        return { .api_result = VK_ERROR_INITIALIZATION_FAILED };
    VkDescriptorPool pool {};
    const auto       result =
        create_descriptor_pool(device, dispatch.create_pool, { max_sets, sizes }, pool);
    if (result != VK_SUCCESS) return { .api_result = result };
    return {
        .arena = Some(rstd::sync::Arc<DescriptorArenaGeneration>::make(device, pool, dispatch)),
    };
}

auto DescriptorArenaGeneration::Allocate(const rstd::sync::Arc<DescriptorArenaGeneration>& arena,
                                         VkDescriptorSetLayout                             layout)
    -> DescriptorSetAllocationResult {
    VkDescriptorSet set {};
    const auto      result = allocate_descriptor_set(
        arena->device(), arena->dispatch().allocate_sets, arena->pool(), layout, set);
    if (result != VK_SUCCESS) return { .api_result = result };
    return { .lease = { .handle = set, .layout = layout, .owner = Some(arena.clone()) } };
}

auto DescriptorLeaseAllocator::allocate(VkDevice device, DescriptorDeviceDispatch dispatch,
                                        DescriptorPoolDemand demand, VkDescriptorSetLayout layout)
    -> DescriptorSetAllocationResult {
    if (! device || ! layout || ! dispatch.valid())
        return { .api_result = VK_ERROR_INITIALIZATION_FAILED };
    if (m_pool.is_some()) {
        const auto& pool = *m_pool;
        if (pool->device() != device || ! same_allocator(pool->dispatch(), dispatch) ||
            pool->dispatch().update_sets != dispatch.update_sets)
            return { .api_result = VK_ERROR_INITIALIZATION_FAILED };
        auto allocated = DescriptorArenaGeneration::Allocate(pool, layout);
        if (! pool_exhausted(allocated.api_result)) return allocated;
    }

    auto created = DescriptorArenaGeneration::Create(device, demand.sets, demand.sizes, dispatch);
    if (! created.created()) return { .api_result = created.api_result };
    auto allocated = DescriptorArenaGeneration::Allocate(*created.arena, layout);
    if (allocated.allocated()) m_pool = rstd::move(created.arena);
    return allocated;
}

void DescriptorLeaseAllocator::clear() { m_pool = None(); }

DescriptorBatch::Pool::Pool(VkDevice device, VkDescriptorPool handle,
                            PFN_vkDestroyDescriptorPool destroy) noexcept
    : device(device), handle(handle), destroy(destroy) {}

DescriptorBatch::Pool::Pool(Pool&& other) noexcept
    : device(other.device),
      handle(other.handle),
      destroy(other.destroy),
      layouts(rstd::move(other.layouts)),
      allocated(other.allocated) {
    other.handle = VK_NULL_HANDLE;
}

DescriptorBatch::Pool::~Pool() {
    if (handle) destroy(device, handle, nullptr);
}

auto DescriptorBatch::Pool::find(DescriptorSetKey key) -> LayoutSets* {
    for (auto& entry : layouts)
        if (entry.key == key) return &entry;
    return nullptr;
}

auto DescriptorBatch::Pool::allocate(PFN_vkAllocateDescriptorSets allocate, DescriptorSetKey key,
                                     VkDescriptorSet& output, DescriptorAllocationCounts& counts)
    -> VkResult {
    VkDescriptorSet set {};
    const auto      result = allocate_descriptor_set(device, allocate, handle, key.layout, set);
    if (result != VK_SUCCESS) return result;
    ++allocated;
    ++counts.sets;
    auto* entry = find(key);
    if (! entry) {
        layouts.push(LayoutSets { .key = key });
        entry = &layouts[layouts.len() - usize(1)];
    }
    entry->sets.push(VkDescriptorSet(set));
    ++entry->cursor;
    output = set;
    return VK_SUCCESS;
}

DescriptorBatch::DescriptorBatch(const DescriptorRecycler* recycler, uint64_t generation,
                                 VkDevice device, DescriptorDeviceDispatch dispatch,
                                 DescriptorPoolDemand demand)
    : m_recycler(recycler),
      m_generation(generation),
      m_device(device),
      m_dispatch(dispatch),
      m_sets(demand.sets) {
    m_sizes.extend_from_slice(demand.sizes.as_raw_ptr(), demand.sizes.len());
}

DescriptorBatch::DescriptorBatch(DescriptorBatch&& other) noexcept { *this = rstd::move(other); }

auto DescriptorBatch::operator=(DescriptorBatch&& other) noexcept -> DescriptorBatch& {
    if (this == &other) return *this;
    m_recycler     = other.m_recycler;
    m_generation   = other.m_generation;
    m_device       = other.m_device;
    m_dispatch     = other.m_dispatch;
    m_sets         = other.m_sets;
    m_sizes        = rstd::move(other.m_sizes);
    m_pools        = rstd::move(other.m_pools);
    other.m_device = VK_NULL_HANDLE;
    return *this;
}

auto DescriptorBatch::allocate(DescriptorSetKey key, VkDescriptorSet& output,
                               DescriptorAllocationCounts& counts) -> VkResult {
    if (! m_device || ! key.layout) return VK_ERROR_INITIALIZATION_FAILED;
    for (auto& pool : m_pools) {
        auto* entry = pool.find(key);
        if (entry && entry->cursor < entry->sets.len()) {
            output = entry->sets[entry->cursor++];
            return VK_SUCCESS;
        }
    }

    if (! m_pools.is_empty()) {
        auto& pool = m_pools[m_pools.len() - usize(1)];
        if (pool.allocated < m_sets) {
            const auto result = pool.allocate(m_dispatch.allocate_sets, key, output, counts);
            if (! pool_exhausted(result)) return result;
        }
    }

    VkDescriptorPool handle {};
    const auto       created = create_descriptor_pool(
        m_device, m_dispatch.create_pool, { m_sets, m_sizes.as_slice() }, handle);
    if (created != VK_SUCCESS) return created;
    ++counts.pools;
    Pool       pool(m_device, handle, m_dispatch.destroy_pool);
    const auto result = pool.allocate(m_dispatch.allocate_sets, key, output, counts);
    if (result == VK_SUCCESS) m_pools.push(rstd::move(pool));
    return result;
}

auto DescriptorBatch::covers(VkDevice device, DescriptorDeviceDispatch dispatch,
                             DescriptorPoolDemand demand) const -> bool {
    if (m_device != device || m_sets < demand.sets || ! same_allocator(m_dispatch, dispatch))
        return false;
    for (const auto& size : demand.sizes)
        if (descriptor_count(m_sizes.as_slice(), size.type) <
            descriptor_count(demand.sizes, size.type))
            return false;
    return true;
}

void DescriptorBatch::retire() {
    constexpr usize retained_pools(2);
    if (m_pools.len() > retained_pools) {
        auto discard = m_pools.len() - retained_pools;
        m_pools.retain([&](const Pool&) {
            if (discard == usize()) return true;
            --discard;
            return false;
        });
    }
    for (auto& pool : m_pools)
        for (auto& entry : pool.layouts) entry.cursor = {};
}

auto DescriptorRecycler::acquire(VkDevice device, DescriptorDeviceDispatch dispatch,
                                 DescriptorPoolDemand demand) -> DescriptorBatch {
    if (! device || ! demand.sets || ! allocation_available(dispatch)) return {};
    auto best = m_idle.len();
    for (usize i {}; i < m_idle.len(); ++i)
        if (m_idle[i].covers(device, dispatch, demand) &&
            (best == m_idle.len() || m_idle[i].m_sets <= m_idle[best].m_sets))
            best = i;
    if (best != m_idle.len()) return m_idle.remove(best);
    return DescriptorBatch(this, m_generation, device, dispatch, demand);
}

void DescriptorRecycler::release(DescriptorBatch batch, bool reusable) {
    if (! reusable || batch.m_recycler != this || batch.m_generation != m_generation ||
        batch.m_pools.is_empty())
        return;
    constexpr usize idle_batches(3);
    if (m_idle.len() == idle_batches) (void)m_idle.remove(usize());
    batch.retire();
    m_idle.push(rstd::move(batch));
}

void DescriptorRecycler::clear() {
    ++m_generation;
    m_idle.clear();
}
} // namespace vvk
