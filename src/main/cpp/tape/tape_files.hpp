// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_TAPE_FILES_HPP
#define DXFG_TAPE_TAPE_FILES_HPP

#include "compressor.hpp"
#include "error.hpp"
#include "text_format.hpp"

#include <cstddef>
#include <cstdint>

/// The names of the files of a tape as QD's FileWriterImpl and FileUtils make them: the time file, the zip entry, the
/// files of a split tape and their retention (storageTime, storageSize), and the values of the options of the split.
namespace dxfg::tape {

/// The longest time (Long.MAX_VALUE): an unlimited TimePeriod ("inf"), storageTime and storageSize by default.
constexpr std::int64_t UNLIMITED = INT64_MAX;

/// Whether a character ends a directory in a path, as File.separator of the JDK on the platform; on Windows '/' too,
/// which Windows takes as a separator (QD there would take "dir.d/tape" for a file with the extension ".d/tape").
bool isDirectorySeparator(char c);

/// Whether a character ends a directory in a path, as Path.getFileName() of the JDK splits it.
bool isPathSeparator(char c);

/// The extension of a kind of compression (StreamCompression.getExtension()): ".gz", ".zip" or "".
const char *compressionExtensionOf(Compression kind);

/// The ends of the name of a tape that its time file replaces (FileWriterImpl and FileUtils.getTimeFilePath): the
/// extension of the compression if the name ends with it in this case (the container extension), and before it the
/// extension of the data file from the last '.' (FileUtils.retrieveExtension: none when it has a directory separator or
/// the timestamp marker '~').
struct TimeFileEnds {
    std::size_t container = 0;
    std::size_t extension = 0;
};

TimeFileEnds timeFileEndsOf(const char *path, std::size_t size, Compression kind);

/// The time file of a tape (FileUtils.getTimeFilePath): the name of the tape with ".time" in place of the extension of
/// the data file, before the container extension; allocated with malloc, nullptr when out of memory.
char *timeFilePathOf(const char *path, Compression kind);

/// The name of the zip entry of a file: the file name (Path.getFileName()) without a lower-case ".zip" only
/// (StreamCompression.stripExtension); in the path.
void zipEntryNameOf(const char *path, const char *&name, std::size_t &size);

/// TimePeriod.valueOf of QD: "inf" in any case, or [P][<n>D][T][<n>H][<n>M][<n>[.<n>]][S] with the letters in any case
/// and at least one part, the seconds rounded to milliseconds (Math.round of the double). Only ASCII digits.
bool parseTimePeriod(const char *text, std::size_t size, std::int64_t &millis);

/// A long of ConfigUtil of QD: "max" in any case, or a decimal number (BigDecimal: a sign, a fraction, an exponent)
/// with an optional multiplier k, M, G, T (powers of 1000) or Ki, Mi, Gi, Ti (powers of 1024) in any case, which must
/// be a whole number within the range of a long. Only ASCII digits.
bool parseConfigLong(const char *text, std::size_t size, std::int64_t &value);

/// The files of a split tape (the file name has the timestamp marker '~'), as TimestampedFilenameFilter and
/// FileWriterImpl name and delete them: the name of a file is the name of the tape with the time of the file in place
/// of '~' (TimeFormat.DEFAULT.withTimeZone(): yyyyMMdd-HHmmss+hhmm in the local time zone).
class SplitFiles {
  public:
    SplitFiles() = default;
    SplitFiles(const SplitFiles &) = delete;
    SplitFiles &operator=(const SplitFiles &) = delete;
    ~SplitFiles();

    /// Takes the path of the tape (with one '~' in its file name) and the kind of its compression; timeFile tells
    /// whether each file has a time file. False when out of memory.
    bool init(const char *path, Compression kind, bool timeFile, Error &error);

    /// TimestampedFilenameFilter.getPathForTime: the path of the next file, named by the time or by a second after the
    /// last name, whichever is later. Valid until the next call; timePath() is the path of its time file.
    const char *pathForTime(std::int64_t timeMillis);

    /// The time file of the path of the last pathForTime() (by the extension of the name of the tape, as
    /// FileWriterImpl.getTimeFilePath).
    const char *timePath() const {
        return timePath_;
    }

    /// FileWriterImpl.deleteOldFiles: lists the files of the tape in its directory (with a time file when the tape has
    /// them), sorted by their time, and deletes the older ones that the newest ones (at least one) leave out of
    /// storageTime before now or of storageSize bytes, each with its time file first. A failure deletes nothing more
    /// (QD logs it).
    void deleteOldFiles(std::int64_t now, std::int64_t storageTime, std::int64_t storageSize);

  private:
    struct Found {
        std::int64_t time;
        std::size_t index;
        std::size_t nameOffset;
    };

    static void visit(void *self, const char *name);
    static int compareFound(const void *left, const void *right);
    bool accept(const char *name, std::int64_t &time);
    const char *pathOf(const char *name);
    const char *timePathOf(const char *path, std::size_t extension);

    // The directory with its separator ("" for none), the parts of the file name around '~' and the container
    // extension, the extension of the data file of the tape, and whether its files have time files.
    char *directory_ = nullptr;
    std::size_t directorySize_ = 0;
    char *prefix_ = nullptr;
    std::size_t prefixSize_ = 0;
    char *suffix_ = nullptr;
    std::size_t suffixSize_ = 0;
    std::size_t containerSize_ = 0;
    std::size_t extensionSize_ = 0;
    bool timeFile_ = false;
    text::TimeFormat nameFormat_;
    std::int64_t lastTimeForPath_ = 0;
    // The path of the last file and of its time file, and a path for the listing.
    char *path_ = nullptr;
    char *timePath_ = nullptr;
    char *scratch_ = nullptr;
    char *scratchTime_ = nullptr;
    std::size_t pathCapacity_ = 0;
    // The listing of deleteOldFiles(): the files found and their names one after another.
    Found *found_ = nullptr;
    std::size_t foundCount_ = 0;
    std::size_t foundCapacity_ = 0;
    char *names_ = nullptr;
    std::size_t namesSize_ = 0;
    std::size_t namesCapacity_ = 0;
    bool listFailed_ = false;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_TAPE_FILES_HPP
