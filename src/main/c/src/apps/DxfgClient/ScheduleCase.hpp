// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "Common.hpp"

#include <dxfg_api.h>

#include "CommandLineParser.hpp"
#include "CommandsContext.hpp"
#include "CommandsRegistry.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace dxfg {
inline Command scheduleCase{
    "ScheduleCase",
    {"sch"},
    "",
    "sch [<properties>] [<ipfFilePath>]",
    {"sch %defaultIpfFilePath%"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext &context) {
        puts("== Schedule ==");

        std::size_t argIndex = 0;
        const auto address = dxfg::CommandLineParser::parseAddress(args, argIndex, context.getDefaultIpfFilePath());

        dxfg_v4_system_set_property(isolateThread, "com.dxfeed.schedule.download", "auto");

        dxfg_instrument_profile_reader_t *reader{};
        dxfg_v4_InstrumentProfileReader_new(isolateThread, &reader);
        dxfg_instrument_profile_list *profiles{};
        dxfg_v4_InstrumentProfileReader_readFromFileAsHandles(isolateThread, reader, address.c_str(), &profiles);

        for (int i = 0; i < profiles->size; ++i) {
            dxfg_instrument_profile_t *profile = profiles->elements[i];
            dxfg_schedule_t *schedule{};
            dxfg_v4_Schedule_getInstanceByProfileHandle(isolateThread, profile, &schedule);
            const char *name{};
            dxfg_v4_Schedule_getName(isolateThread, schedule, &name);

            printf("  Schedule %s\n", name);
            dxfg_v4_String_release(isolateThread, name);
            dxfg_v4_JavaObjectHandler_release(isolateThread, &schedule->handler);

            dxfg_string_list *venues{};
            dxfg_v4_Schedule_getTradingVenuesByProfileHandle(isolateThread, profile, &venues);

            for (int j = 0; j < venues->size; ++j) {
                dxfg_schedule_t *schedule2{};
                dxfg_v4_Schedule_getInstanceByProfileHandleWithVenue(isolateThread, profile, venues->elements[j],
                                                                     &schedule2);
                const char *name2{};
                dxfg_v4_Schedule_getName(isolateThread, schedule2, &name2);

                printf("  Schedule %s\n", name2);
                dxfg_v4_String_release(isolateThread, name2);
                dxfg_v4_JavaObjectHandler_release(isolateThread, &schedule2->handler);
            }

            dxfg_v4_string_list_release(isolateThread, venues);

            const char *s{};
            dxfg_v4_InstrumentProfile_getSymbol(isolateThread, profiles->elements[i], &s);

            printf("  Schedule %s\n", s);
            dxfg_v4_String_release(isolateThread, s);
        }

        dxfg_v4_instrument_profile_list_release(isolateThread, profiles);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &reader->handler);
    }};

inline Command schedule2Case{"Schedule2Case",
                             {"sch2"},
                             "",
                             "sch2 [<properties>]",
                             {},
                             [](const Command & /*self*/, graal_isolatethread_t *isolateThread,
                                const std::vector<std::string> & /*args*/, const dxfg::CommandsContext & /*context*/) {
                                 puts("== Schedule2 ==");

                                 dxfg_v4_system_set_property(isolateThread, "com.dxfeed.schedule.download", "auto");

                                 dxfg_schedule_t *schedule{};
                                 dxfg_v4_Schedule_getInstanceByDefinition(isolateThread, "(tz=GMT;de=2300;0=)",
                                                                          &schedule);
                                 dxfg_day_t *day{};
                                 dxfg_v4_Schedule_getDayById(isolateThread, schedule, 42, &day);
                                 int32_t dayId = 0;
                                 dxfg_v4_Day_getDayId(isolateThread, day, &dayId);

                                 printf("  dayId %d should be 42\n", dayId);

                                 const char *timeZoneGetId{};
                                 dxfg_v4_Schedule_getTimeZone_getID(isolateThread, schedule, &timeZoneGetId);

                                 printf("  timeZoneGetId = %s\n", timeZoneGetId);

                                 const char *name{};
                                 dxfg_v4_Schedule_getName(isolateThread, schedule, &name);

                                 printf("  schedule %s\n", name);
                                 dxfg_v4_String_release(isolateThread, name);
                                 dxfg_v4_String_release(isolateThread, timeZoneGetId);
                                 dxfg_v4_Day_release(isolateThread, day);
                                 dxfg_v4_JavaObjectHandler_release(isolateThread, &schedule->handler);
                             }};

} // namespace dxfg