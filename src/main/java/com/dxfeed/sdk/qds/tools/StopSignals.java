// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.dxfeed.sdk.system.SdkFeatures;
import org.graalvm.nativeimage.c.function.CFunction;
import org.graalvm.nativeimage.c.function.CFunction.Transition;

/**
 * The stop signals of {@code Qds record}: Ctrl+C (SIGINT), SIGTERM and, on Windows, Ctrl+Break (SIGBREAK). The handler
 * is in the C++ part of the library ({@code src/main/cpp/tape/stop_signals.cpp}): the isolate has signal handling off
 * on Windows, and signal handling is global for the process. The first signal is stored for the lifetime of the run,
 * which polls it; the next one ends the process with the default action of the signal.
 *
 * <p>The handler is installed while a run lasts and the handlers it replaced (of the application, or the default)
 * come back after it; runs at the same time in one process share it and the first signal: it stops them all, a run
 * that starts while one stops after a signal included. A signal that the process ignores stays ignored. The functions are internal to the library (not
 * exported) and linked with the writer, so like {@link TapeWriterNative} the calls are behind
 * {@link SdkFeatures#TAPE_WRITER_LINKED}.
 */
final class StopSignals {

    private static int runs; // the runs that have the handler installed; guarded by the class

    private StopSignals() {
    }

    /**
     * Installs the handler for one more run.
     *
     * @return {@code true} if the handler is installed, {@code false} if the library has none or the system refused it
     */
    static synchronized boolean install() {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            return false;
        }

        if (runs == 0 && Calls.qds_record_stop_signals_install() != 0) {
            return false;
        }

        runs++;

        return true;
    }

    /** Ends the use of the handler by one run: the last one restores the handlers that the install replaced. */
    static synchronized void uninstall() {
        if (runs > 0 && --runs == 0) {
            Calls.qds_record_stop_signals_uninstall();
        }
    }

    /**
     * The first stop signal received since the handler was installed.
     *
     * @return its number, or 0
     */
    static int received() {
        return SdkFeatures.TAPE_WRITER_LINKED ? Calls.qds_record_stop_signals_received() : 0;
    }

    /** The name of a signal for the log; the numbers are the same on Windows, Linux and macOS. */
    static String name(final int signal) {
        switch (signal) {
        case 2:
            return "SIGINT (Ctrl+C)";
        case 15:
            return "SIGTERM";
        case 21:
            return "SIGBREAK (Ctrl+Break)";
        default:
            return "signal " + signal;
        }
    }

    /** The functions of stop_signals.hpp; they only touch the handlers and an atomic value. */
    static final class Calls {
        private Calls() {
        }

        @CFunction(transition = Transition.NO_TRANSITION)
        static native int qds_record_stop_signals_install();

        @CFunction(transition = Transition.NO_TRANSITION)
        static native int qds_record_stop_signals_received();

        @CFunction(transition = Transition.NO_TRANSITION)
        static native void qds_record_stop_signals_uninstall();
    }
}
