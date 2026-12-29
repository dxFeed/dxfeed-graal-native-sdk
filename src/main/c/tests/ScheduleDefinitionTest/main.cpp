// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// dxfg_v4_Schedule_getDefinition returns the string that defines the schedule (QDS 3.326), and the library carries the
// default schedules of its QDS version: the US equities trading 23/5 from 2026-12-06 and the Canadian exchanges of
// QDS 3.359.

#include <doctest.h>
#include <dxfg_api.h>

#include <cstdint>
#include <string>
#include <utility>

namespace dxfg {
namespace test {

namespace {

constexpr const char *DEFINITION = "(tz=America/New_York;0=p04000930r09301600a16002000)";

graal_isolatethread_t *isolateThread() {
    static graal_isolatethread_t *thread = [] {
        graal_isolate_t *isolate = nullptr;
        graal_isolatethread_t *result = nullptr;

        return graal_create_isolate(nullptr, &isolate, &result) == 0 ? result : nullptr;
    }();

    return thread;
}

// 2026-12-06 20:15 EST, Sunday: the end of the trading day of Friday and the start of the one of Monday 2026-12-07.
constexpr std::int64_t SUNDAY_20_15_ET = 1796606100000LL;
// 2026-12-06 21:00 EST: the pre-market session of Monday 2026-12-07 starts, 23/5 trading begins.
constexpr std::int64_t SUNDAY_21_00_ET = 1796608800000LL;
// 2026-12-07 20:15 EST: the end of the trading day of Monday.
constexpr std::int64_t MONDAY_20_15_ET = 1796692500000LL;
// 2026-12-07 09:30 EST: the regular session of Monday starts.
constexpr std::int64_t MONDAY_09_30_ET = 1796653800000LL;
// 2026-12-07 16:15 EST: the after-market session of the Toronto Stock Exchange starts.
constexpr std::int64_t MONDAY_16_15_ET = 1796678100000LL;

using SessionAt = std::pair<int, std::int64_t>;
using DayBounds = std::pair<std::int64_t, std::int64_t>;

// A default schedule by its definition, e.g. "XNAS()", released at the end of the scope.
struct ScheduleHolder {
    graal_isolatethread_t *thread;
    dxfg_v4_schedule_t *schedule = nullptr;

    ScheduleHolder(graal_isolatethread_t *thread, const char *definition) : thread(thread) {
        if (dxfg_v4_Schedule_getInstanceByDefinition(thread, definition, &schedule) != DXFG_EXECUTE_SUCCESSFULLY) {
            dxfg_v4_exception_t *exception = nullptr;

            schedule = nullptr;
            dxfg_v4_get_and_clear_thread_exception(thread, &exception);

            if (exception != nullptr) {
                dxfg_v4_Exception_release(thread, exception);
            }
        }
    }

    ScheduleHolder(const ScheduleHolder &) = delete;
    ScheduleHolder &operator=(const ScheduleHolder &) = delete;

    ~ScheduleHolder() {
        if (schedule != nullptr) {
            dxfg_v4_JavaObjectHandler_release(thread, &schedule->handler);
        }
    }

    std::string timeZoneId() const {
        const char *id = nullptr;

        if (dxfg_v4_Schedule_getTimeZone_getID(thread, schedule, &id) != DXFG_EXECUTE_SUCCESSFULLY || id == nullptr) {
            return {};
        }

        std::string result(id);

        dxfg_v4_String_release(thread, id);

        return result;
    }

    // The type and the start time of the session that contains the time, or {-1, -1} on an error.
    SessionAt sessionAt(std::int64_t time) const {
        dxfg_v4_session_t *session = nullptr;
        dxfg_v4_session_type_t type{};
        std::int64_t start = -1;

        if (dxfg_v4_Schedule_getSessionByTime(thread, schedule, time, &session) != DXFG_EXECUTE_SUCCESSFULLY) {
            return {-1, -1};
        }

        const bool ok = dxfg_v4_Session_getType(thread, session, &type) == DXFG_EXECUTE_SUCCESSFULLY &&
                        dxfg_v4_Session_getStartTime(thread, session, &start) == DXFG_EXECUTE_SUCCESSFULLY;

        dxfg_v4_Session_release(thread, session);

        return ok ? SessionAt{static_cast<int>(type), start} : SessionAt{-1, -1};
    }

    // The start and the end time of the day, or {-1, -1} on an error.
    DayBounds dayBounds(std::int32_t yearMonthDay) const {
        dxfg_v4_day_t *day = nullptr;
        std::int64_t start = -1;
        std::int64_t end = -1;

        if (dxfg_v4_Schedule_getDayByYearMonthDay(thread, schedule, yearMonthDay, &day) != DXFG_EXECUTE_SUCCESSFULLY) {
            return {-1, -1};
        }

        const bool ok = dxfg_v4_Day_getStartTime(thread, day, &start) == DXFG_EXECUTE_SUCCESSFULLY &&
                        dxfg_v4_Day_getEndTime(thread, day, &end) == DXFG_EXECUTE_SUCCESSFULLY;

        dxfg_v4_Day_release(thread, day);

        return ok ? DayBounds{start, end} : DayBounds{-1, -1};
    }
};

} // namespace

TEST_CASE("The definition of a schedule") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_schedule_t *schedule = nullptr;

    REQUIRE(dxfg_v4_Schedule_getInstanceByDefinition(thread, DEFINITION, &schedule) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(schedule != nullptr);

    SUBCASE("Is the string given to dxfg_v4_Schedule_getInstanceByDefinition") {
        char *definition = nullptr;

        REQUIRE(dxfg_v4_Schedule_getDefinition(thread, schedule, &definition) == 0);
        REQUIRE(definition != nullptr);
        CHECK(std::string(definition) == DEFINITION);
        dxfg_v4_String_release(thread, definition);
    }

    SUBCASE("A NULL out pointer is an error") {
        CHECK(dxfg_v4_Schedule_getDefinition(thread, schedule, nullptr) == DXFG_EXECUTE_FAIL);

        dxfg_exception_t *exception = nullptr;

        CHECK(dxfg_v4_get_and_clear_thread_exception(thread, &exception) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(exception != nullptr);
        dxfg_v4_Exception_release(thread, exception);
    }

    dxfg_v4_JavaObjectHandler_release(thread, &schedule->handler);
}

TEST_CASE("The default schedules of US equities trade 23/5 from 2026-12-06") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    for (const char *definition : {"EquityUS()", "NewYorkETH()", "XNAS()", "ARCX()"}) {
        CAPTURE(definition);

        const ScheduleHolder holder(thread, definition);

        REQUIRE(holder.schedule != nullptr);
        CHECK(holder.timeZoneId() == "America/New_York");

        // The trading day ends at 20:15 New York time; it ended at midnight before QDS 3.359.
        CHECK(holder.dayBounds(20261207) == DayBounds{SUNDAY_20_15_ET, MONDAY_20_15_ET});

        // The pre-market session of Monday starts at 21:00 on Sunday, after 45 minutes without trading.
        CHECK(holder.sessionAt(SUNDAY_21_00_ET - 1) == SessionAt{DXFG_SESSION_TYPE_NO_TRADING, SUNDAY_20_15_ET});
        CHECK(holder.sessionAt(SUNDAY_21_00_ET) == SessionAt{DXFG_SESSION_TYPE_PRE_MARKET, SUNDAY_21_00_ET});
        CHECK(holder.sessionAt(MONDAY_09_30_ET) == SessionAt{DXFG_SESSION_TYPE_REGULAR, MONDAY_09_30_ET});
    }
}

TEST_CASE("The default schedules of the Canadian exchanges, Gettex and the OPRA trading hours of QDS 3.359") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    SUBCASE("The Toronto Stock Exchange is in Canada/Eastern and has an after-market session") {
        const ScheduleHolder holder(thread, "XTSE()");

        REQUIRE(holder.schedule != nullptr);
        // The native image knows the legacy time zone identifier; an unknown one would fall back to GMT.
        CHECK(holder.timeZoneId() == "Canada/Eastern");
        CHECK(holder.sessionAt(MONDAY_09_30_ET) == SessionAt{DXFG_SESSION_TYPE_REGULAR, MONDAY_09_30_ET});
        CHECK(holder.sessionAt(MONDAY_16_15_ET) == SessionAt{DXFG_SESSION_TYPE_AFTER_MARKET, MONDAY_16_15_ET});
    }

    SUBCASE("The new schedules are defined") {
        const std::pair<const char *, const char *> schedules[] = {
            {"XMOD()", "Canada/Eastern"},
            {"NEON()", "Canada/Eastern"},
            {"XCNQ()", "Canada/Eastern"},
            {"Gettex()", "Europe/Berlin"},
            {"Gettex_CERT()", "Europe/Berlin"},
            {"OPRA_GTH_EQ()", "America/New_York"},
            {"OPRA15_GTH_IDX()", "America/New_York"},
            {"OPRA15_GTH_ETF()", "America/New_York"},
        };

        for (const auto &[definition, timeZoneId] : schedules) {
            CAPTURE(definition);

            const ScheduleHolder holder(thread, definition);

            REQUIRE(holder.schedule != nullptr);
            CHECK(holder.timeZoneId() == timeZoneId);
        }
    }
}

} // namespace test
} // namespace dxfg
