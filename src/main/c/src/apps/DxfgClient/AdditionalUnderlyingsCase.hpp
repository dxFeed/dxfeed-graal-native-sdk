// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "Common.hpp"

#include <dxfg_api.h>

#include "CommandLineParser.hpp"
#include "CommandsContext.hpp"
#include "CommandsRegistry.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace dxfg {
inline Command additionalUnderlyingsCase{
    "AdditionalUnderlyingsCase",
    {"au"},
    "",
    "au [<properties>]",
    {},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> & /*args*/,
       const dxfg::CommandsContext & /*context*/) {
        puts("== AdditionalUnderlyings ==");

        {
            puts("-- dxfg_v4_AdditionalUnderlyings_EMPTY(..., !NULL) --");

            dxfg_additional_underlyings_t *additionalUnderlyings{};
            auto result = dxfg_v4_AdditionalUnderlyings_EMPTY(isolateThread, &additionalUnderlyings);

            printf("  dxfg_v4_AdditionalUnderlyings_EMPTY() -> %d", result);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf(", %p\n", additionalUnderlyings->handler.java_object_handle);
                dxfg_v4_JavaObjectHandler_release(isolateThread, &additionalUnderlyings->handler);
            } else {
                putchar('\n');
                getException(isolateThread);
            }
        }

        {
            puts("-- dxfg_v4_AdditionalUnderlyings_EMPTY(..., NULL) --");

            auto result = dxfg_v4_AdditionalUnderlyings_EMPTY(isolateThread, nullptr);

            printf("  dxfg_v4_AdditionalUnderlyings_EMPTY() -> %d", result);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                puts(", The result is successful, but there must be an error.");
            } else {
                putchar('\n');
                getException(isolateThread);
            }
        }

        auto run_dxfg_v4_AdditionalUnderlyings_valueOf = [](graal_isolatethread_t *isolateThread, const char *text) {
            dxfg_additional_underlyings_t *additionalUnderlyings{};
            auto result = dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, text, &additionalUnderlyings);

            printf("  dxfg_v4_AdditionalUnderlyings_valueOf() -> %d", result);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf(", %p\n", additionalUnderlyings->handler.java_object_handle);
                dxfg_v4_JavaObjectHandler_release(isolateThread, &additionalUnderlyings->handler);
            } else {
                putchar('\n');
                getException(isolateThread);
            }
        };

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_valueOf(..., "FIS 53; US$ 45.46", !NULL) --)");
            run_dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, "FIS 53; US$ 45.46");
        }

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_valueOf(..., "", !NULL) --)");
            run_dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, "");
        }

        {
            puts("-- dxfg_v4_AdditionalUnderlyings_valueOf(..., NULL, !NULL) --");
            run_dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, nullptr);
        }

        auto run_dxfg_v4_AdditionalUnderlyings_valueOfMap = [](graal_isolatethread_t *isolateThread,
                                                               const dxfg_string_to_double_map_entry_t *mapEntries,
                                                               std::int32_t size) {
            dxfg_additional_underlyings_t *additionalUnderlyings{};
            const dxfg_v4_string_to_double_map_entry_list map{
                size, const_cast<dxfg_string_to_double_map_entry_t *>(mapEntries)};
            auto result = dxfg_v4_AdditionalUnderlyings_valueOfMap(isolateThread, &map, &additionalUnderlyings);

            printf("  dxfg_v4_AdditionalUnderlyings_valueOfMap(%p, %d) -> %d", mapEntries, size, result);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf(", %p\n", additionalUnderlyings->handler.java_object_handle);
                dxfg_v4_JavaObjectHandler_release(isolateThread, &additionalUnderlyings->handler);
            } else {
                putchar('\n');
                getException(isolateThread);
            }
        };
        {
            std::vector<dxfg_string_to_double_map_entry_t> mapEntries{{"FIS", 53}, {"US$", 45.46}, {"ABC", 123}};

            {
                puts(
                    R"(-- dxfg_v4_AdditionalUnderlyings_valueOfMap(..., )"
                    R"({{"FIS", 53}, {"US$", 45.46}, {"ABC", 123}}, ...)--)");
                run_dxfg_v4_AdditionalUnderlyings_valueOfMap(isolateThread, mapEntries.data(),
                                                             static_cast<std::int32_t>(mapEntries.size()));
            }

            {
                std::vector<dxfg_string_to_double_map_entry_t> mapEntries2{{"FIS", 53}, {"US$", 45.46}, {"", 0}};

                puts(
                    R"(-- dxfg_v4_AdditionalUnderlyings_valueOfMap(..., )"
                    R"({{"FIS", 53}, {"US$", 45.46}, {"", 0}}, ...) --)");
                run_dxfg_v4_AdditionalUnderlyings_valueOfMap(isolateThread, mapEntries2.data(),
                                                             static_cast<std::int32_t>(mapEntries2.size()));
            }

            {
                puts(
                    R"(-- dxfg_v4_AdditionalUnderlyings_valueOfMap(..., )"
                    R"({{"FIS", 53}, {"US$", 45.46}, {"ABC", 123}}, 0, ...) --)");
                run_dxfg_v4_AdditionalUnderlyings_valueOfMap(isolateThread, mapEntries.data(), 0);
            }

            {
                puts("-- dxfg_v4_AdditionalUnderlyings_valueOfMap(..., NULL, 0, ...) --");
                run_dxfg_v4_AdditionalUnderlyings_valueOfMap(isolateThread, nullptr, 0);
            }
        }

        auto run_dxfg_v4_AdditionalUnderlyings_getSPCFromText = [](graal_isolatethread_t *isolateThread,
                                                                   const char *text, const char *symbol) {
            double spc = 0.0;
            int32_t result = dxfg_v4_AdditionalUnderlyings_getSPCFromText(isolateThread, text, symbol, &spc);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  spc = %g\n", spc);
            } else {
                getException(isolateThread);
            }
        };

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_getSPCFromText(..., "FIS 53; US$ 45.46", "US$", ...) --)");
            run_dxfg_v4_AdditionalUnderlyings_getSPCFromText(isolateThread, "FIS 53; US$ 45.46", "US$");
        }

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_getSPCFromText(..., "FIS 53; USB 45.46", "US$", ...) --)");
            run_dxfg_v4_AdditionalUnderlyings_getSPCFromText(isolateThread, "FIS 53; USB 45.46", "US$");
        }

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_getSPCFromText(..., "FIS 53; US$ 45.46", "", ...) --)");
            run_dxfg_v4_AdditionalUnderlyings_getSPCFromText(isolateThread, "FIS 53; US$ 45.46", "");
        }

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_getSPCFromText(..., "FIS 53; US$ 45.46", nullptr, ...) --)");
            run_dxfg_v4_AdditionalUnderlyings_getSPCFromText(isolateThread, "FIS 53; US$ 45.46", nullptr);
        }

        {
            puts(R"(-- dxfg_v4_AdditionalUnderlyings_getSPCFromText(..., nullptr, nullptr, ...) --)");
            run_dxfg_v4_AdditionalUnderlyings_getSPCFromText(isolateThread, nullptr, nullptr);
        }

        do {
            puts(R"(-- valueOf("FIS 53; US$ 45.46") + getText() --)");
            dxfg_additional_underlyings_t *additionalUnderlyings{};
            auto result =
                dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, "FIS 53; US$ 45.46", &additionalUnderlyings);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  handle = %p\n", additionalUnderlyings->handler.java_object_handle);
            } else {
                getException(isolateThread);

                break;
            }

            char *text = {};
            result = dxfg_v4_AdditionalUnderlyings_getText(isolateThread, additionalUnderlyings, &text);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  text = %s\n", text);

                dxfg_v4_String_release(isolateThread, text);
            } else {
                getException(isolateThread);
            }

            dxfg_v4_JavaObjectHandler_release(isolateThread, &additionalUnderlyings->handler);
        } while (false);

        do {
            puts(R"(-- valueOf("FIS 53; US$ 45.46") + getMap() --)");
            dxfg_additional_underlyings_t *additionalUnderlyings{};
            auto result =
                dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, "FIS 53; US$ 45.46", &additionalUnderlyings);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  handle = %p\n", additionalUnderlyings->handler.java_object_handle);
            } else {
                getException(isolateThread);

                break;
            }

            dxfg_v4_string_to_double_map_entry_list *map = {};

            result = dxfg_v4_AdditionalUnderlyings_getMap(isolateThread, additionalUnderlyings, &map);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                puts("  map entries:");
                for (int i = 0; i < map->size; i++) {
                    printf("  [%d]: key = '%s', value = %g\n", i, map->elements[i].key, map->elements[i].value);
                }

                dxfg_v4_string_to_double_map_entry_list_release(isolateThread, map);
            } else {
                getException(isolateThread);
            }

            dxfg_v4_JavaObjectHandler_release(isolateThread, &additionalUnderlyings->handler);
        } while (false);

        do {
            puts(R"(-- valueOf("FIS 53; US$ 45.46") + getSPC("US$") --)");
            dxfg_additional_underlyings_t *additionalUnderlyings{};
            auto result =
                dxfg_v4_AdditionalUnderlyings_valueOf(isolateThread, "FIS 53; US$ 45.46", &additionalUnderlyings);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  handle = %p\n", additionalUnderlyings->handler.java_object_handle);
            } else {
                getException(isolateThread);

                break;
            }

            double spc = 0.0;

            result = dxfg_v4_AdditionalUnderlyings_getSPC(isolateThread, additionalUnderlyings, "US$", &spc);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  spc = %g\n", spc);
            } else {
                getException(isolateThread);
            }

            dxfg_java_object_handler *clone = {};

            dxfg_v4_JavaObjectHandler_clone(
                isolateThread, reinterpret_cast<dxfg_java_object_handler *>(additionalUnderlyings), &clone);
            dxfg_v4_JavaObjectHandler_release(isolateThread, &additionalUnderlyings->handler);

            result = dxfg_v4_AdditionalUnderlyings_getSPC(
                isolateThread, reinterpret_cast<dxfg_additional_underlyings_t *>(clone), "FIS", &spc);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                printf("  spc = %g\n", spc);
            } else {
                getException(isolateThread);
            }

            dxfg_v4_JavaObjectHandler_release(isolateThread, clone);
        } while (false);
    }};
} // namespace dxfg