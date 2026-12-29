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
inline Command systemPropertiesCase{"SystemPropertiesCase",
                                    {"sp"},
                                    "",
                                    "sp [<properties>]",
                                    {},
                                    [](const Command & /*self*/, graal_isolatethread_t *isolateThread,
                                       const std::vector<std::string> & /*args*/,
                                       const dxfg::CommandsContext & /*context*/) {
                                        puts("== SystemProperties ==");

                                        const char *propertyName = "property-name";
                                        const char *string{};
                                        dxfg_v4_system_get_property(isolateThread, propertyName, &string);

                                        printf("\"%s\" must not be equal to \"property-value\"\n", string);

                                        dxfg_v4_system_release_property(isolateThread, string);
                                        dxfg_v4_system_set_property(isolateThread, "property-name", "property-value");

                                        const char *value{};
                                        dxfg_v4_system_get_property(isolateThread, propertyName, &value);

                                        printf("\"%s\" must be equal to \"property-value\"\n", value);
                                        dxfg_v4_system_release_property(isolateThread, value);
                                    }};
} // namespace dxfg