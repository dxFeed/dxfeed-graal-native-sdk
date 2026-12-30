// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// dxfg_v4_Schedule_verifySchedule and dxfg_v4_Schedule_verifyDefaults (QDS 3.360): valid data gives an empty list, data
// with a problem gives the list, and rejected data gives an exception. The first one does not cache a schedule, the
// second one does not change the defaults. Its own executable: it installs a logging listener, which cannot be removed
// from the isolate, and changes the schedule defaults of the isolate.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace dxfg {
namespace test {

namespace {

constexpr const char *ILLEGAL_ARGUMENT = "java.lang.IllegalArgumentException";

// The messages of the log.
struct LogMessages {
    std::mutex mutex;
    std::vector<std::string> messages;

    static void call(graal_isolatethread_t * /* thread */, dxfg_v4_logging_level_t /* level */, int64_t /* timestamp */,
                     const char * /* threadName */, int64_t /* threadId */, const char * /* loggerName */,
                     const char *message, dxfg_v4_exception_t * /* exception */, const char * /* formattedMessage */,
                     void *userData) {
        auto *self = static_cast<LogMessages *>(userData);
        std::lock_guard lock(self->mutex);

        self->messages.emplace_back(message == nullptr ? "" : message);
    }

    // The number of the messages that contain the text.
    std::ptrdiff_t count(const std::string &text) {
        std::lock_guard lock(mutex);

        return std::count_if(messages.begin(), messages.end(), [&text](const std::string &message) {
            return message.find(text) != std::string::npos;
        });
    }
};

LogMessages logMessages; // Static: the listener is never removed.

// The isolate of all the cases, with the logging listener installed.
graal_isolatethread_t *isolateThread() {
    static graal_isolatethread_t *thread = []() -> graal_isolatethread_t * {
        const Isolate isolate;
        dxfg_v4_logging_listener_t *listener = nullptr;

        if (isolate.thread == nullptr ||
            dxfg_v4_system_set_property(isolate.thread, "log.className",
                                        "com.devexperts.logging.InterceptableLogging") != DXFG_EXECUTE_SUCCESSFULLY ||
            dxfg_v4_logging_listener_new(isolate.thread, &LogMessages::call, &logMessages, &listener) !=
                DXFG_EXECUTE_SUCCESSFULLY ||
            dxfg_v4_logging_set_listener(isolate.thread, listener) != DXFG_EXECUTE_SUCCESSFULLY) {
            return nullptr;
        }

        return isolate.thread;
    }();

    return thread;
}

// Copies the list and releases it.
std::vector<std::string> take(graal_isolatethread_t *thread, dxfg_v4_string_list *list) {
    REQUIRE(list != nullptr);

    std::vector<std::string> result;

    for (int32_t i = 0; i < list->size; ++i) {
        result.emplace_back(list->elements[i]);
    }

    CHECK(dxfg_v4_string_list_release(thread, list) == DXFG_EXECUTE_SUCCESSFULLY);

    return result;
}

std::vector<std::string> verifySchedule(graal_isolatethread_t *thread, const std::string &definition) {
    dxfg_v4_string_list *problems = nullptr;

    REQUIRE(dxfg_v4_Schedule_verifySchedule(thread, definition.c_str(), &problems) == DXFG_EXECUTE_SUCCESSFULLY);

    return take(thread, problems);
}

std::vector<std::string> verifyDefaults(graal_isolatethread_t *thread, const std::string &data) {
    dxfg_v4_string_list *problems = nullptr;

    REQUIRE(dxfg_v4_Schedule_verifyDefaults(thread, data.data(), static_cast<int32_t>(data.size()), &problems) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    return take(thread, problems);
}

// Whether a schedule can be created from the definition; the exception of a failure is cleared.
bool hasSchedule(graal_isolatethread_t *thread, const std::string &definition) {
    dxfg_v4_schedule_t *schedule = nullptr;

    if (dxfg_v4_Schedule_getInstanceByDefinition(thread, definition.c_str(), &schedule) != DXFG_EXECUTE_SUCCESSFULLY) {
        CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);

        return false;
    }

    dxfg_v4_JavaObjectHandler_release(thread, &schedule->handler);

    return true;
}

} // namespace

TEST_CASE("The verification of a schedule definition") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    SUBCASE("A valid definition has no problems") {
        CHECK(verifySchedule(thread, "(tz=America/New_York;0=p04000930r09301600a16002000)").empty());
        // The venue is in the default schedules.
        CHECK(verifySchedule(thread, "XNAS()").empty());
    }

    SUBCASE("A definition with a non-critical problem gives the problem and is not cached") {
        const std::string definition = "(tz=America/New_York;0=p04000930r09301600a16002000;verifiedKey=1)";
        const auto problems = verifySchedule(thread, definition);

        REQUIRE(problems.size() == 1);
        CHECK(problems[0].find("verifiedKey") != std::string::npos);
        // The verification does not write to the log.
        CHECK(logMessages.count("verifiedKey") == 0);

        // A new schedule writes its problems to the log, a cached one does not: the verification cached nothing.
        CHECK(hasSchedule(thread, definition));
        CHECK(logMessages.count("verifiedKey") == 1);
        CHECK(hasSchedule(thread, definition));
        CHECK(logMessages.count("verifiedKey") == 1);
    }

    SUBCASE("A rejected definition is an error and does not write the list") {
        for (const char *definition :
             {"", "no parentheses", "XNAS();", "(0=09301600)", "(tz=America/New_York;0=x09301600)",
              "A(tz=America/New_York;0=09301600);B(tz=America/New_York;0=09301600)"}) {
            CAPTURE(definition);

            dxfg_v4_string_list *problems = nullptr;

            CHECK(dxfg_v4_Schedule_verifySchedule(thread, definition, &problems) == DXFG_EXECUTE_FAIL);
            CHECK(problems == nullptr);
            CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);
        }
    }

    SUBCASE("A NULL pointer is an error") {
        dxfg_v4_string_list *problems = nullptr;

        CHECK(dxfg_v4_Schedule_verifySchedule(thread, nullptr, &problems) == DXFG_EXECUTE_FAIL);
        CHECK(problems == nullptr);
        CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);
        CHECK(dxfg_v4_Schedule_verifySchedule(thread, "XNAS()", nullptr) == DXFG_EXECUTE_FAIL);
        CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);
    }
}

TEST_CASE("The verification of schedule defaults does not change the defaults") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    // Newer than the defaults of the library, so dxfg_v4_Schedule_setDefaults() applies them.
    const std::string valid = "date=20990101-000000+0000\n"
                              "hd.VerifiedDays=20300101\n"
                              "tv.VerifiedVenue=tz=America/New_York;hd=VerifiedDays;0=p04000930r09301600a16002000\n";

    // The defaults of the library: they have XNAS and do not have the venue of the data.
    REQUIRE(hasSchedule(thread, "XNAS()"));
    REQUIRE_FALSE(hasSchedule(thread, "VerifiedVenue()"));

    // Valid data has no problems, nor has empty data.
    CHECK(verifyDefaults(thread, valid).empty());
    CHECK(verifyDefaults(thread, "").empty());
    CHECK_FALSE(hasSchedule(thread, "VerifiedVenue()"));

    // Data with a non-critical problem gives the problem.
    const auto problems = verifyDefaults(thread, valid + "tv.OtherVenue=tz=GMT;0=09301600;verifiedDefaultsKey=1\n");

    CHECK_FALSE(problems.empty());
    CHECK(std::all_of(problems.begin(), problems.end(), [](const std::string &problem) {
        return problem.find("verifiedDefaultsKey") != std::string::npos;
    }));
    CHECK(logMessages.count("verifiedDefaultsKey") == 0);
    CHECK_FALSE(hasSchedule(thread, "VerifiedVenue()"));
    CHECK_FALSE(hasSchedule(thread, "OtherVenue()"));

    // Rejected data is an error and does not write the list.
    const std::string rejected = valid + "hd.VerifiedDays=20300102\n";
    dxfg_v4_string_list *list = nullptr;

    CHECK(dxfg_v4_Schedule_verifyDefaults(thread, rejected.data(), static_cast<int32_t>(rejected.size()), &list) ==
          DXFG_EXECUTE_FAIL);
    CHECK(list == nullptr);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);
    CHECK_FALSE(hasSchedule(thread, "VerifiedVenue()"));

    // Wrong arguments.
    CHECK(dxfg_v4_Schedule_verifyDefaults(thread, nullptr, 0, &list) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);
    CHECK(dxfg_v4_Schedule_verifyDefaults(thread, valid.data(), -1, &list) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);
    CHECK(list == nullptr);
    CHECK(dxfg_v4_Schedule_verifyDefaults(thread, valid.data(), static_cast<int32_t>(valid.size()), nullptr) ==
          DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_ARGUMENT);

    // The defaults of the library are still in use: a definition that is not cached yet finds their venue.
    CHECK(hasSchedule(thread, "XNAS(name=afterVerification)"));

    // The control: the same data does change the defaults when it is set.
    CHECK(dxfg_v4_Schedule_setDefaults(thread, valid.data(), static_cast<int32_t>(valid.size())) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(hasSchedule(thread, "VerifiedVenue()"));
    CHECK_FALSE(hasSchedule(thread, "XNAS(name=afterSetDefaults)"));
}

} // namespace test
} // namespace dxfg
