// SPDX-License-Identifier: MIT
#include "aeolus/platforms/hosted.hpp"
#include "aeolus/platforms/linux_epoll.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <cerrno>

namespace
{
int target_fd = -1;
int injected_errno = 0;
unsigned attempts = 0;
bool short_write = false;
} // namespace

extern "C" ssize_t __real_write(int, const void*, size_t);
extern "C" ssize_t __wrap_write(int fd, const void* data, size_t length)
{
    if (fd == target_fd)
    {
        ++attempts;
        if (injected_errno != 0)
        {
            errno = injected_errno;
            injected_errno = 0;
            return -1;
        }
        if (short_write)
        {
            short_write = false;
            return 0;
        }
    }
    return __real_write(fd, data, length);
}

TEST(PublishedWake, InterruptedWriteRetriesAndErrorsRemainObservable)
{
    for (const int fault : {EINTR, EIO, 0})
    {
        aeolus::static_storage<1U, 1U, 1U> storage{};
        aeolus::linux_platform::static_epoll_storage<1U> epoll_storage{};
        aeolus::hosted::mutex_sync sync;
        aeolus::linux_platform::epoll_reactor reactor;
        aeolus::executor executor;
        aeolus::executor_config config{};
        config.max_sources = 1;
        config.max_work_items = 1;
        config.max_timers = 1;
        config.sync = sync.ops();
        config.clock = aeolus::linux_platform::monotonic_clock_ops();
        config.wait = reactor.ops();
        ASSERT_EQ(executor.init(config, storage), aeolus::status::ok);
        ASSERT_EQ(reactor.init(executor, epoll_storage), aeolus::status::ok);
        target_fd = reactor.native_wakeup_fd();
        attempts = 0;
        injected_errno = fault;
        short_write = fault == 0;
        const auto wait = reactor.ops();
        wait.wake(wait.context);
        target_fd = -1;
        if (fault == EINTR)
        {
            EXPECT_EQ(attempts, 2U);
            EXPECT_EQ(reactor.wake_health(), aeolus::status::ok);
            EXPECT_EQ(reactor.wake_error_count(), 0U);
            EXPECT_EQ(reactor.poll_ready_fds(), aeolus::status::ok);
        }
        else
        {
            EXPECT_EQ(attempts, 1U);
            EXPECT_EQ(reactor.wake_health(), aeolus::status::platform_error);
            EXPECT_EQ(reactor.last_wake_errno(), EIO);
            EXPECT_EQ(reactor.wake_error_count(), 1U);
            EXPECT_EQ(wait.wait_until(wait.context, 0, false), aeolus::status::platform_error);
        }
        EXPECT_EQ(reactor.deinit(), aeolus::status::ok);
        EXPECT_EQ(executor.deinit(), aeolus::status::ok);
    }
}
