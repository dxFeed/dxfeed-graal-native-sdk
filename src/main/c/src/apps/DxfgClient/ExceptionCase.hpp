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
inline Command exceptionCase{"ExceptionCase",
                      {"ex"},
                      "",
                      "ex [<properties>]",
                      {},
                      [](const Command & /*self*/, graal_isolatethread_t *isolateThread,
                         const std::vector<std::string> & /*args*/, const dxfg::CommandsContext & /*context*/) {
                          puts("== Exception ==");

                          dxfg_java_object_handler *object{};

                          if (dxfg_v4_throw_exception(isolateThread, &object) != DXFG_EXECUTE_SUCCESSFULLY) {
                              getException(isolateThread);
                          }

                          dxfg_v4_JavaObjectHandler_release(isolateThread, object);
                      }};
} // namespace dxfg