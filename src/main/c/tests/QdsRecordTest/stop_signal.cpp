// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// QdsStopSignal: runs a command, sends it stop signals and returns its exit code. The process test of `Qds record`
// (QdsRecordProcess.cmake) uses it, since CTest cannot press Ctrl+C.
//
//   QdsStopSignal <int|term> <delay-ms> <count> <interval-ms> <timeout-ms> <command> [<argument>...]
//
// <delay-ms> after the start it sends <count> signals, <interval-ms> apart: on Linux and macOS SIGINT (int) or SIGTERM
// (term); on Windows the console event Ctrl+Break to the process group of the command, which the C runtime there turns
// into SIGBREAK (a process group of its own ignores Ctrl+C, so Ctrl+Break stands for both). A command that has not
// ended <timeout-ms> after the first signal is killed.
//
// It prints the time from the first signal to the end of the command and returns the exit code of the command: 128 + the
// signal number when a signal ended it on Linux and macOS, 124 when it was killed on the timeout, 125 on an error of its
// own. A command that ends before the first signal is an error.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#ifdef _WIN32
#    include <windows.h>
#else
#    include <csignal>
#    include <sys/types.h>
#    include <sys/wait.h>
#    include <unistd.h>
#endif

namespace {

constexpr int TIMEOUT_CODE = 124;
constexpr int ERROR_CODE = 125;

using Clock = std::chrono::steady_clock;

long long millisSince(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

#ifdef _WIN32

// The command line of CreateProcess: each argument quoted as the C runtime parses it.
std::string commandLine(int argc, char **argv) {
    std::string line;

    for (int i = 0; i < argc; i++) {
        if (i > 0) {
            line += ' ';
        }

        line += '"';
        std::size_t backslashes = 0;

        for (const char *c = argv[i]; *c != '\0'; c++) {
            if (*c == '\\') {
                backslashes++;
                continue;
            }

            line.append(*c == '"' ? backslashes * 2 + 1 : backslashes, '\\');
            backslashes = 0;
            line += *c;
        }

        line.append(backslashes * 2, '\\');
        line += '"';
    }

    return line;
}

class Child {
    PROCESS_INFORMATION process_{};

  public:
    bool start(int argc, char **argv) {
        // The console event needs a console that the command shares; a helper run without one makes a hidden one.
        // The standard handles (the pipes of CTest) are taken before, as a new console would replace them.
        HANDLE handles[] = {GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE),
                            GetStdHandle(STD_ERROR_HANDLE)};

        if (GetConsoleCP() == 0 && AllocConsole()) {
            ShowWindow(GetConsoleWindow(), SW_HIDE);
        }

        STARTUPINFOA startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;

        for (HANDLE handle : handles) {
            if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
                SetHandleInformation(handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            }
        }

        startup.hStdInput = handles[0];
        startup.hStdOutput = handles[1];
        startup.hStdError = handles[2];
        std::string line = commandLine(argc, argv);

        if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NEW_PROCESS_GROUP, nullptr, nullptr,
                            &startup, &process_)) {
            std::fprintf(stderr, "QdsStopSignal: cannot start %s: error %lu\n", argv[0], GetLastError());

            return false;
        }

        return true;
    }

    // Waits for the end of the command up to the given time; true if it has ended.
    bool wait(long long millis) {
        return WaitForSingleObject(process_.hProcess, static_cast<DWORD>(millis)) == WAIT_OBJECT_0;
    }

    bool signal(bool) {
        return GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, process_.dwProcessId) != 0;
    }

    int kill() {
        TerminateProcess(process_.hProcess, TIMEOUT_CODE);
        wait(INFINITE);

        return TIMEOUT_CODE;
    }

    int code() {
        DWORD code = ERROR_CODE;
        GetExitCodeProcess(process_.hProcess, &code);

        return static_cast<int>(code);
    }
};

#else

class Child {
    pid_t pid_ = -1;
    int status_ = 0;
    bool ended_ = false;

  public:
    bool start(int, char **argv) {
        pid_ = fork();

        if (pid_ < 0) {
            std::perror("QdsStopSignal: fork");

            return false;
        }

        if (pid_ == 0) {
            execvp(argv[0], argv);
            std::perror("QdsStopSignal: exec");
            _exit(ERROR_CODE);
        }

        return true;
    }

    bool wait(long long millis) {
        const auto start = Clock::now();

        while (!ended_) {
            const pid_t result = waitpid(pid_, &status_, WNOHANG);

            if (result == pid_) {
                ended_ = true;
                break;
            }

            if (millis >= 0 && millisSince(start) >= millis) {
                break;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return ended_;
    }

    bool signal(bool term) {
        return ::kill(pid_, term ? SIGTERM : SIGINT) == 0;
    }

    int kill() {
        ::kill(pid_, SIGKILL);
        wait(-1);

        return TIMEOUT_CODE;
    }

    int code() const {
        if (WIFEXITED(status_)) {
            return WEXITSTATUS(status_);
        }

        if (WIFSIGNALED(status_)) {
            return 128 + WTERMSIG(status_);
        }

        return ERROR_CODE;
    }
};

#endif

bool parse(const char *text, long long &value) {
    char *end = nullptr;
    value = std::strtoll(text, &end, 10);

    return end != text && *end == '\0' && value >= 0;
}

} // namespace

int main(int argc, char **argv) {
    long long delay = 0;
    long long count = 0;
    long long interval = 0;
    long long timeout = 0;

    if (argc < 7 || (std::strcmp(argv[1], "int") != 0 && std::strcmp(argv[1], "term") != 0) ||
        !parse(argv[2], delay) || !parse(argv[3], count) || count < 1 || !parse(argv[4], interval) ||
        !parse(argv[5], timeout)) {
        std::fprintf(stderr, "Usage: QdsStopSignal <int|term> <delay-ms> <count> <interval-ms> <timeout-ms> <command> "
                             "[<argument>...]\n");

        return ERROR_CODE;
    }

    const bool term = std::strcmp(argv[1], "term") == 0;
    Child child;

    if (!child.start(argc - 6, argv + 6)) {
        return ERROR_CODE;
    }

    if (child.wait(delay)) {
        std::fprintf(stderr, "QdsStopSignal: the command ended before the first signal with %d\n", child.code());

        return ERROR_CODE;
    }

    const auto first = Clock::now();
    bool ended = false;

    for (long long i = 0; i < count && !ended; i++) {
        if (i > 0) {
            ended = child.wait(interval);

            if (ended) {
                break;
            }
        }

        if (!child.signal(term)) {
            std::fprintf(stderr, "QdsStopSignal: cannot send signal %lld\n", i + 1);
            child.kill();

            return ERROR_CODE;
        }

        std::fprintf(stderr, "QdsStopSignal: signal %lld sent %lld ms after the first one\n", i + 1, millisSince(first));
    }

    if (!ended && !child.wait(timeout)) {
        std::fprintf(stderr, "QdsStopSignal: the command has not ended %lld ms after the first signal: killed\n",
                     timeout);

        return child.kill();
    }

    const int code = child.code();
    std::fprintf(stderr, "QdsStopSignal: the command ended %lld ms after the first signal with %d\n", millisSince(first),
                 code);

    return code;
}
