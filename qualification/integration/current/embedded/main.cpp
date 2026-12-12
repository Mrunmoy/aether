// SPDX-License-Identifier: MIT
#include <aeolus/aeolus.hpp>
#include <aeolus/platforms/baremetal.hpp>
#include <aether/core/channel.hpp>
#include <ouroboros/spsc_queue.hpp>
#include <ouroboros/version.hpp>

static_assert(ouroboros::version::k_packed == 0x020001);
extern "C" int c_sdk_check(void);
namespace
{
struct context
{
    ouroboros::spsc_inline<std::uint32_t, 1, ouroboros::single_context> ring;
    bool passed{};
};
void execute(aeolus::work_id, void* data) noexcept
{
    auto& state = *static_cast<context*>(data);
    std::uint32_t value{};
    state.passed = state.ring.push(42) == ouroboros::status::k_ok &&
                   state.ring.push(43) == ouroboros::status::k_full &&
                   state.ring.pop(value) == ouroboros::status::k_ok && value == 42;
}
} // namespace
extern "C" int sdk_check(void)
{
    if (c_sdk_check() != 0)
        return 1;
    context state;
    aeolus::executor executor;
    aeolus::static_storage<1, 1, 1> storage;
    aeolus::virtual_clock clock;
    aeolus::executor_config config{};
    config.max_sources = config.max_work_items = config.max_timers = 1;
#if defined(__ARM_ARCH_7A__)
    config.sync = aeolus::baremetal::cortex_a_sync_ops();
#else
    config.sync = aeolus::baremetal::cortex_m_sync_ops();
#endif
    config.clock = clock.ops();
    if (executor.init(config, storage) != aeolus::status::ok ||
        !executor.post({execute, nullptr, &state}).ok() ||
        executor.poll_one().code != aeolus::status::ok || !state.passed ||
        executor.deinit() != aeolus::status::ok)
        return 2;
    return 0;
}
