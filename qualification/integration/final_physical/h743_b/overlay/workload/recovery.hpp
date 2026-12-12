// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace aether::qualification::h743
{
struct recovery_counts
{
    std::uint32_t accepted{}, replied{}, cancelled{}, expired{}, transport_failed{};
    std::uint32_t collected{}, duplicate_takes_rejected{}, stale_responses_rejected{};
    std::uint32_t requests_drained{}, generations{}, fault_line{};
};
/// Caller-serialized logical sender failure/reopen check; no physical transport claim.
recovery_counts verify_recovery() noexcept;
} // namespace aether::qualification::h743
