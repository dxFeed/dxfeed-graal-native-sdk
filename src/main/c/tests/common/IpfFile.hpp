// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace dxfg {
namespace test {

// An IPF file of the stocks in the current directory, deleted at the end. Each write moves the time of the file
// forward: the updater of the filter compares the last modified times.
struct IpfFile {
    std::filesystem::path path;

    explicit IpfFile(const std::string &name) : path(name) {
    }

    IpfFile(const IpfFile &) = delete;
    IpfFile &operator=(const IpfFile &) = delete;

    ~IpfFile() {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    bool write(const std::vector<std::string> &symbols) {
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << "#STOCK::=TYPE,SYMBOL\n";

            for (const auto &symbol : symbols) {
                file << "STOCK," << symbol << "\n";
            }

            file << "##COMPLETE\n";

            if (!file) {
                return false;
            }
        }

        static int shift = 0;
        std::error_code error;
        std::filesystem::last_write_time(
            path, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(2 * ++shift), error);

        return !error;
    }

    // The expression of a dynamic filter of the file, reloaded every period.
    std::string expression(const std::string &period = "1s") const {
        return "ipf[" + path.generic_string() + ",update=" + period + "]";
    }
};

} // namespace test
} // namespace dxfg
