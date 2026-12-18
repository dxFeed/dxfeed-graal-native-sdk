// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <NetTest/TimerResolution.hpp>

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#    include <timeapi.h>
#endif

namespace dxfg {
namespace nettest {

namespace {

constexpr unsigned PERIOD_MS = 1;

} // namespace

TimerResolution::TimerResolution(bool wanted) {
#ifdef _WIN32
    if (wanted && timeBeginPeriod(PERIOD_MS) == TIMERR_NOERROR) {
        periodMs_ = PERIOD_MS;
    }
#else
    static_cast<void>(wanted);
    static_cast<void>(PERIOD_MS);
#endif
}

TimerResolution::~TimerResolution() {
#ifdef _WIN32
    if (periodMs_ != 0) {
        timeEndPeriod(periodMs_);
    }
#endif
}

std::optional<std::int64_t> TimerResolution::periodNs() const {
    if (periodMs_ == 0) {
        return std::nullopt;
    }

    return static_cast<std::int64_t>(periodMs_) * 1'000'000;
}

} // namespace nettest
} // namespace dxfg
