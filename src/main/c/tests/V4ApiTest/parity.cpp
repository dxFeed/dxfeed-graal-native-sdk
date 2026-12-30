// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The older functions next to their dxfg_v4_ twins: the same results, and the objects of one generation work with the
// functions of the other. The macro is defined empty before the headers, which disables the deprecation of the older
// functions (the way integrators can silence it).
#define DXFG_DEPRECATED(message)

#include <doctest.h>
#include <dxfg_api.h>

#include "isolate.hpp"

#include <string>

namespace dxfg {
namespace test {

TEST_CASE("The older and the v4 functions create equal objects that each generation releases") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_time_period_t *older = dxfg_TimePeriod_valueOf2(thread, "PT1M30S");
    dxfg_v4_time_period_t *v4 = nullptr;

    REQUIRE(older != nullptr);
    REQUIRE(dxfg_v4_TimePeriod_valueOfString(thread, "PT1M30S", &v4) == DXFG_EXECUTE_SUCCESSFULLY);

    int32_t equal = 0;

    CHECK(dxfg_v4_Object_equals(thread, &older->handler, &v4->handler, &equal) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(equal == 1);
    CHECK(dxfg_Object_equals(thread, &older->handler, &v4->handler) == 1);
    CHECK(dxfg_TimePeriod_getSeconds(thread, v4) == 90);

    // Each one is released by the other generation's release function.
    CHECK(dxfg_v4_JavaObjectHandler_release(thread, &older->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_JavaObjectHandler_release(thread, &v4->handler) == DXFG_EXECUTE_SUCCESSFULLY);

    const char *olderString = dxfg_TimeZone_getID(thread, nullptr);

    CHECK(olderString == nullptr); // An error of the older function: NULL.

    dxfg_exception_t *exception = dxfg_get_and_clear_thread_exception_t(thread);

    CHECK(exception != nullptr);
    CHECK(dxfg_v4_Exception_release(thread, exception) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("The exception of a failed function is taken by either generation") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_Exception_release(thread, dxfg_get_and_clear_thread_exception_t(thread)); // Left by an earlier test.

    // An older function fails, the v4 function takes the exception.
    CHECK(dxfg_TimePeriod_valueOf2(thread, "not a period") == nullptr);

    dxfg_v4_exception_t *v4Exception = nullptr;

    REQUIRE(dxfg_v4_get_and_clear_thread_exception(thread, &v4Exception) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(v4Exception != nullptr);

    const std::string className = v4Exception->class_name == nullptr ? "" : v4Exception->class_name;

    dxfg_Exception_release(thread, v4Exception);

    // A v4 function fails with the same exception, the older function takes it.
    dxfg_v4_time_period_t *period = nullptr;

    CHECK(dxfg_v4_TimePeriod_valueOfString(thread, "not a period", &period) == DXFG_EXECUTE_FAIL);

    dxfg_exception_t *olderException = dxfg_get_and_clear_thread_exception_t(thread);

    REQUIRE(olderException != nullptr);
    CHECK(className == (olderException->class_name == nullptr ? "" : olderException->class_name));
    CHECK(dxfg_get_and_clear_thread_exception_t(thread) == nullptr);

    dxfg_Exception_release(thread, olderException);
}

TEST_CASE("A twin returns -1 where the older function returns INT32_MIN") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    CHECK(dxfg_TimeZone_setRawOffset(thread, nullptr, 0) == INT32_MIN);

    dxfg_exception_t *exception = dxfg_get_and_clear_thread_exception_t(thread);

    CHECK(exception != nullptr);
    dxfg_Exception_release(thread, exception);

    CHECK(dxfg_v4_TimeZone_setRawOffset(thread, nullptr, 0) == DXFG_EXECUTE_FAIL);

    exception = dxfg_get_and_clear_thread_exception_t(thread);

    CHECK(exception != nullptr);
    dxfg_Exception_release(thread, exception);
}

TEST_CASE("The older and the v4 functions of the system properties give the same values") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);
    REQUIRE(dxfg_system_set_property(thread, "dxfg.v4.parity.property", "parity value") == DXFG_EXECUTE_SUCCESSFULLY);

    // A property: a string of the older function is released by the v4 release function, and the other way round.
    const char *olderValue = dxfg_system_get_property(thread, "dxfg.v4.parity.property");
    const char *v4Value = nullptr;

    REQUIRE(olderValue != nullptr);
    REQUIRE(dxfg_v4_system_get_property(thread, "dxfg.v4.parity.property", &v4Value) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(v4Value != nullptr);
    CHECK(std::string(olderValue) == std::string(v4Value));
    CHECK(dxfg_v4_system_release_property(thread, olderValue) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_system_release_property(thread, v4Value) == DXFG_EXECUTE_SUCCESSFULLY);

    // A missing property: NULL from both, without an exception.
    const char *v4Missing = "any value that the function overwrites";

    CHECK(dxfg_system_get_property(thread, "dxfg.v4.parity.missing.property") == nullptr);
    CHECK(dxfg_v4_system_get_property(thread, "dxfg.v4.parity.missing.property", &v4Missing) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(v4Missing == nullptr);
    CHECK(dxfg_get_and_clear_thread_exception_t(thread) == nullptr);
}

} // namespace test
} // namespace dxfg
