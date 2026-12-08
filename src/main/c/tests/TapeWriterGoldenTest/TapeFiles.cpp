// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "TapeFiles.hpp"

#include "TapeContainers.hpp"

#include <ctime>
#include <filesystem>
#include <set>
#include <system_error>

namespace dxfg {
namespace test {

namespace {

std::string lowerCase(std::string text) {
    for (char &c : text) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }

    return text;
}

bool endsWith(const std::string &text, const std::string &suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The offset of the first byte that differs, or the size of the shorter one.
size_t firstDifference(const std::string &a, const std::string &b) {
    size_t i = 0;

    while (i < a.size() && i < b.size() && a[i] == b[i]) {
        i++;
    }

    return i;
}

std::string describeDifference(const std::string &what, const std::string &actual, const std::string &golden) {
    return what + " differs from the golden one at the byte " + std::to_string(firstDifference(actual, golden)) + " (" +
           std::to_string(actual.size()) + " bytes, the golden one " + std::to_string(golden.size()) + ")";
}

// Whether a DOS date and time (local) is a time of this run: from an hour ago up to now, in steps of 2 seconds.
bool isTimeOfThisRun(uint32_t dosDateTime) {
    std::tm tm{};

    tm.tm_year = static_cast<int>(dosDateTime >> 25) + 80;
    tm.tm_mon = static_cast<int>(dosDateTime >> 21 & 15) - 1;
    tm.tm_mday = static_cast<int>(dosDateTime >> 16 & 31);
    tm.tm_hour = static_cast<int>(dosDateTime >> 11 & 31);
    tm.tm_min = static_cast<int>(dosDateTime >> 5 & 63);
    tm.tm_sec = static_cast<int>(dosDateTime & 31) * 2;
    tm.tm_isdst = -1;

    const std::time_t time = std::mktime(&tm);
    const double age = std::difftime(std::time(nullptr), time);

    return time != static_cast<std::time_t>(-1) && age >= -2 && age < 3600;
}

std::set<std::string> listFiles(const std::string &directory, std::error_code &error) {
    std::set<std::string> files{};

    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        files.insert(it->path().filename().string());
    }

    return files;
}

std::string join(const std::set<std::string> &names) {
    std::string text;

    for (const auto &name : names) {
        text += (text.empty() ? "" : ", ") + name;
    }

    return "[" + text + "]";
}

} // namespace

TapeCompression tapeCompression(const SpecTape &tape) {
    const std::string options = lowerCase(tape.options);
    const size_t key = options.find("compression=");

    if (key != std::string::npos) {
        const size_t from = key + 12;
        const std::string name = options.substr(from, options.find_first_of(",[", from) - from);

        return name == "gzip" ? TapeCompression::GZIP : name == "zip" ? TapeCompression::ZIP : TapeCompression::NONE;
    }

    const std::string file = lowerCase(tape.file);

    return endsWith(file, ".gz") ? TapeCompression::GZIP
           : endsWith(file, ".zip") ? TapeCompression::ZIP
                                    : TapeCompression::NONE;
}

std::string compareTapeFile(const std::string &actual, const std::string &golden, TapeCompression compression) {
    if (compression == TapeCompression::NONE) {
        return actual == golden ? "" : describeDifference("The file", actual, golden);
    }

    const bool zip = compression == TapeCompression::ZIP;
    TapeContainer actualContainer{};
    TapeContainer goldenContainer{};
    std::string actualData;
    std::string goldenData;
    std::string error;

    if (!readContainer(golden, zip, goldenData, goldenContainer, error)) {
        return "The golden file: " + error;
    }

    if (!readContainer(actual, zip, actualData, actualContainer, error)) {
        return error;
    }

    if (actualContainer.fields != goldenContainer.fields) {
        return "The container differs: " + actualContainer.fields + "; the golden one: " + goldenContainer.fields;
    }

    if (actualData != goldenData) {
        return describeDifference("The decompressed data", actualData, goldenData);
    }

    if (zip && !isTimeOfThisRun(actualContainer.dosDateTime)) {
        return "The time of the zip entry is not the local time of its writing";
    }

    return "";
}

std::string compareTapeFiles(const std::string &directory, const std::string &goldenDirectory,
                             TapeCompression compression) {
    std::error_code error{};
    const auto written = listFiles(directory, error);

    if (error) {
        return "Cannot list " + directory + ": " + error.message();
    }

    const auto golden = listFiles(goldenDirectory, error);

    if (error) {
        return "No golden tape in " + goldenDirectory + ": run the Maven build first";
    }

    if (written != golden) {
        return "The files " + join(written) + " are not the golden ones " + join(golden);
    }

    std::string differences;

    for (const auto &name : written) {
        std::string actual;
        std::string expected;

        if (!readFile(directory + "/" + name, actual) || !readFile(goldenDirectory + "/" + name, expected)) {
            differences += name + ": cannot read it. ";
            continue;
        }

        const std::string difference = compareTapeFile(actual, expected, compression);

        if (!difference.empty()) {
            differences += name + ": " + difference + ". ";
        }
    }

    return differences;
}

bool recreateDirectory(const std::string &directory) {
    std::error_code error{};

    std::filesystem::remove_all(directory, error);

    return std::filesystem::create_directories(directory, error) && !error;
}

void removeDirectory(const std::string &directory) {
    std::error_code error{};

    std::filesystem::remove_all(directory, error);
}

} // namespace test
} // namespace dxfg
