// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The resolution of the system timer for a paced run.

#ifndef DXFG_NETTEST_TIMER_RESOLUTION_HPP
#define DXFG_NETTEST_TIMER_RESOLUTION_HPP

#include <cstdint>
#include <optional>

namespace dxfg {
namespace nettest {

// Raises the resolution of the system timer to 1 ms for the life of the object, where the platform's sleep is coarser
// by default: on Windows a sleeping thread wakes on a tick of the system timer, 15.6 ms by default, so a paced generator
// would publish the batches of a tick back to back. Since Windows 10 2004 the change applies to this process only.
// Elsewhere, or when not wanted, the object does nothing.
class TimerResolution {
    unsigned periodMs_ = 0;

  public:
    explicit TimerResolution(bool wanted);
    ~TimerResolution();

    TimerResolution(const TimerResolution &) = delete;
    TimerResolution &operator=(const TimerResolution &) = delete;

    // The period of the timer that the object set, in nanoseconds; empty when it set none.
    std::optional<std::int64_t> periodNs() const;
};

} // namespace nettest
} // namespace dxfg

#endif // DXFG_NETTEST_TIMER_RESOLUTION_HPP
