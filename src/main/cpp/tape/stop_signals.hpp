// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_STOP_SIGNALS_HPP
#define DXFG_TAPE_STOP_SIGNALS_HPP

#include <cstdint>

/// The stop signals of the QDS tool `record` (com.dxfeed.sdk.qds.tools.RecordLifetime): Ctrl+C (SIGINT), SIGTERM and,
/// on Windows, Ctrl+Break (SIGBREAK). The first one is stored for the tool, which then stops cleanly; the handler stays,
/// and the next one ends the process with the default action of that signal. Signal handling is global for the process
/// and the isolate has it off on Windows, so the handler lives here rather than in Java.
///
/// The functions are internal: Java calls them through @CFunction, the library does not export them (no /EXPORT, hidden
/// visibility), and their prefix is not dxfg_, which BuildTapeWriter keeps for the functions of dxfg_v4_qtp_writer.h. They
/// use the C runtime only, like the rest of the writer. Calls of install and uninstall do not overlap (the Java side
/// holds a lock).
extern "C" {

/// Installs the handler of the stop signals and forgets an earlier signal. A signal that the process ignores stays
/// ignored (a shell starts a background job with SIGINT ignored). Returns 0, or -1 if a handler could not be installed
/// (the ones installed are restored then).
std::int32_t qds_record_stop_signals_install();

/// The first stop signal received since the install (its number), or 0.
std::int32_t qds_record_stop_signals_received();

/// Restores the handlers that the install replaced (a handler of the application, or the default).
void qds_record_stop_signals_uninstall();
}

#endif // DXFG_TAPE_STOP_SIGNALS_HPP
