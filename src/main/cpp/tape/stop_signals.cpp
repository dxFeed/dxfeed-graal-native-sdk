// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "stop_signals.hpp"

#include <csignal>

#ifdef _WIN32
#    include <intrin.h>
#else
#    include <signal.h>
#endif

namespace {

#ifdef SIGBREAK
constexpr int SIGNALS[] = {SIGINT, SIGTERM, SIGBREAK};
#else
constexpr int SIGNALS[] = {SIGINT, SIGTERM};
#endif

constexpr int SIGNAL_COUNT = static_cast<int>(sizeof(SIGNALS) / sizeof(SIGNALS[0]));

// The first signal received; written by the handler, read by the polling thread.
volatile long receivedSignal = 0;

// Sets the received signal if none was received yet; returns the earlier one (0 for the first signal).
long exchangeIfFirst(long signalNumber) {
#ifdef _MSC_VER
    return _InterlockedCompareExchange(&receivedSignal, signalNumber, 0);
#else
    long expected = 0;
    __atomic_compare_exchange_n(&receivedSignal, &expected, signalNumber, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);

    return expected;
#endif
}

#ifdef _WIN32
using Previous = void (*)(int);
#else
using Previous = struct sigaction;
#endif

Previous previous[SIGNAL_COUNT];
bool installed[SIGNAL_COUNT];

// The handler is installed (between the install and the uninstall); the handler of Windows re-arms itself only then.
volatile long armed = 0;

void setArmed(long value) {
#ifdef _MSC_VER
    _InterlockedExchange(&armed, value);
#else
    __atomic_store_n(&armed, value, __ATOMIC_SEQ_CST);
#endif
}

extern "C" void onStopSignal(int signalNumber);

bool ignored(const Previous &old) {
#ifdef _WIN32
    return old == SIG_IGN;
#else
    return (old.sa_flags & SA_SIGINFO) == 0 && old.sa_handler == SIG_IGN;
#endif
}

void restore(int index) {
#ifdef _WIN32
    std::signal(SIGNALS[index], previous[index]);
#else
    sigaction(SIGNALS[index], &previous[index], nullptr);
#endif
}

// Installs the handler of the signal at the index; a signal that the process ignores (as a shell starts a background
// job with SIGINT ignored) stays ignored. Returns false if the system refuses the handler.
bool install(int index) {
    const int signalNumber = SIGNALS[index];
#ifdef _WIN32
    const auto result = std::signal(signalNumber, onStopSignal);

    if (result == SIG_ERR) {
        return false;
    }

    previous[index] = result;
#else
    struct sigaction action {};
    action.sa_handler = onStopSignal;
    sigemptyset(&action.sa_mask);
    // SA_ONSTACK: a Go host runs signal handlers on the alternate stack and requires it of every handler.
    action.sa_flags = SA_RESTART | SA_ONSTACK;

    if (sigaction(signalNumber, &action, &previous[index]) != 0) {
        return false;
    }
#endif

    if (ignored(previous[index])) {
        restore(index);
    } else {
        installed[index] = true;
    }

    return true;
}

#ifdef _WIN32
int indexOf(int signalNumber) {
    for (int i = 0; i < SIGNAL_COUNT; i++) {
        if (SIGNALS[i] == signalNumber) {
            return i;
        }
    }

    return -1;
}
#endif

extern "C" void onStopSignal(int signalNumber) {
    if (exchangeIfFirst(signalNumber) != 0) {
        // The second signal: the default action of the signal ends the process (POSIX delivers the raised signal when
        // this handler returns, as it is blocked meanwhile).
#ifdef _WIN32
        std::signal(signalNumber, SIG_DFL);
#else
        struct sigaction action {};
        action.sa_handler = SIG_DFL;
        sigemptyset(&action.sa_mask);
        sigaction(signalNumber, &action, nullptr);
#endif
        std::raise(signalNumber);

        return;
    }

#ifdef _WIN32
    // The C runtime of Windows restores the default action before it calls the handler, which runs on a thread of its
    // own. An uninstall may restore the handlers of the application before the re-arm: it clears `armed` first, so the
    // check after the re-arm sees it and puts the handler of the application back.
    std::signal(signalNumber, onStopSignal);

    if (_InterlockedCompareExchange(&armed, 0, 0) == 0) {
        const int index = indexOf(signalNumber);

        if (index >= 0) {
            std::signal(signalNumber, previous[index]);
        }
    }
#endif
}

} // namespace

extern "C" std::int32_t qds_record_stop_signals_install() {
    qds_record_stop_signals_uninstall();
#ifdef _MSC_VER
    _InterlockedExchange(&receivedSignal, 0);
#else
    __atomic_store_n(&receivedSignal, 0, __ATOMIC_SEQ_CST);
#endif
    setArmed(1);

    for (int i = 0; i < SIGNAL_COUNT; i++) {
        if (!install(i)) {
            qds_record_stop_signals_uninstall();

            return -1;
        }
    }

    return 0;
}

extern "C" std::int32_t qds_record_stop_signals_received() {
#ifdef _MSC_VER
    return static_cast<std::int32_t>(__iso_volatile_load32(reinterpret_cast<const volatile int *>(&receivedSignal)));
#else
    return static_cast<std::int32_t>(__atomic_load_n(&receivedSignal, __ATOMIC_SEQ_CST));
#endif
}

extern "C" void qds_record_stop_signals_uninstall() {
    setArmed(0);

    for (int i = SIGNAL_COUNT - 1; i >= 0; i--) {
        if (installed[i]) {
            restore(i);
            installed[i] = false;
        }
    }
}
