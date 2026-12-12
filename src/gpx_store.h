#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <climits>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace gpxStore {

#ifdef GPX_STORAGE_TEST
constexpr char directory[] = "gpx";
constexpr char workDirectory[] = "gpx/.gpx-logger";
#else
constexpr char directory[] = "/sd/gpx";
constexpr char workDirectory[] = "/sd/gpx/.gpx-logger";
#endif

inline bool exists(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0;
}

inline char recoveryError[48];

inline bool failRecovery(const char* operation, int code = errno) {
    snprintf(recoveryError, sizeof(recoveryError), "SD %s E%d", operation, code);
    return false;
}

inline bool ensureDirectory(const char* path) {
    struct stat info {};
    if (stat(path, &info) == 0) {
        return S_ISDIR(info.st_mode) || failRecovery(path, ENOTDIR);
    }
    if (errno != ENOENT) {
        return failRecovery(path);
    }
    if (mkdir(path, 0777) == 0) {
        return true;
    }
    const int code = errno;
    return failRecovery(path == directory ? "mkdir gpx" : "mkdir .gpx-logger", code);
}

inline std::string documentPath(const std::string& file) {
    return directory + ("/" + file);
}

inline std::string workPath(const std::string& file, const char* extension) {
    return workDirectory + ("/" + file) + extension;
}

inline bool occupied(const std::string& file) {
    return exists(documentPath(file)) || exists(workPath(file, ".bak")) ||
           exists(workPath(file, ".tmp")) || exists(workPath(file, ".txn"));
}

enum class Result { failed, saved, cleanupFailed };

inline bool syncWrite(FILE* out, const std::string& data) {
    const bool ok = fwrite(data.data(), 1, data.size(), out) == data.size() &&
                    fflush(out) == 0 && fsync(fileno(out)) == 0;
    return fclose(out) == 0 && ok;
}

// Redo records include the original bytes in the partially overwritten sector.
// Include the filename in the checksum so a renamed journal cannot be replayed.
constexpr size_t sector = 512;
constexpr size_t maxTail = 2048;
inline uint32_t checksum(const std::string& file, const std::string& data) {
    uint32_t hash = 2166136261u;
    for (unsigned char c : file) hash = (hash ^ c) * 16777619u;
    for (unsigned char c : data) hash = (hash ^ c) * 16777619u;
    return hash;
}

inline bool readRange(const std::string& path, size_t start, size_t length, std::string& data) {
    FILE* in = fopen(path.c_str(), "rb");
    if (!in) return false;
    data.resize(length);
    const bool ok = fseek(in, start, SEEK_SET) == 0 &&
                    fread(data.data(), 1, length, in) == length;
    return fclose(in) == 0 && ok;
}

inline bool prepare(const std::string& file, size_t prefix, const std::string& suffix) {
    const auto path = documentPath(file);
    const auto stage = workPath(file, ".tmp");
    const auto journal = workPath(file, ".txn");
    struct stat info {};
    if (stat(path.c_str(), &info) || info.st_size < 0 || prefix > LONG_MAX - maxTail ||
        size_t(info.st_size) <= prefix || size_t(info.st_size) - prefix > 32 ||
        suffix.size() <= size_t(info.st_size) - prefix || suffix.size() > maxTail - sector)
        return false;

    const uint32_t offset = prefix - prefix % sector;
    const uint32_t oldSize = info.st_size;
    std::string record;
    if (!readRange(path, offset, prefix - offset, record)) return false;
    record += suffix;
    record.append(reinterpret_cast<const char*>(&offset), sizeof(offset));
    record.append(reinterpret_cast<const char*>(&oldSize), sizeof(oldSize));
    const uint32_t sum = checksum(file, record);
    record.append(reinterpret_cast<const char*>(&sum), sizeof(sum));
    FILE* out = fopen(stage.c_str(), "wb");
    if (!out || !syncWrite(out, record)) return false;
    return rename(stage.c_str(), journal.c_str()) == 0;
}

inline uint32_t popWord(std::string& record) {
    uint32_t value;
    record.copy(reinterpret_cast<char*>(&value), sizeof(value), record.size() - sizeof(value));
    record.resize(record.size() - sizeof(value));
    return value;
}

inline Result replay(const std::string& file, int (*removeJournal)(const char*) = unlink) {
    const auto path = documentPath(file);
    const auto journal = workPath(file, ".txn");
    struct stat info {};
    std::string record;
    if (stat(journal.c_str(), &info) || info.st_size <= 12 || info.st_size > maxTail + 12 ||
        !readRange(journal, 0, info.st_size, record)) return Result::failed;
    const auto sum = popWord(record);
    if (checksum(file, record) != sum) return Result::failed;
    const auto oldSize = popWord(record);
    const auto offset = popWord(record);
    if (offset % sector || offset > LONG_MAX - maxTail || oldSize <= offset ||
        oldSize >= offset + record.size() || stat(path.c_str(), &info) ||
        info.st_size < 0 || size_t(info.st_size) < oldSize ||
        size_t(info.st_size) > offset + record.size()) return Result::failed;

    FILE* out = fopen(path.c_str(), "r+b");
    if (!out) return Result::failed;
    if (fseek(out, offset, SEEK_SET)) {
        fclose(out);
        return Result::failed;
    }
    if (!syncWrite(out, record)) return Result::failed;
    return removeJournal(journal.c_str()) == 0 ? Result::saved : Result::cleanupFailed;
}

inline Result publish(const std::string& file, size_t prefix, const std::string& suffix) {
    if (prefix == 0) {
        if (occupied(file)) return Result::failed;
        const auto stage = workPath(file, ".tmp");
        FILE* out = fopen(stage.c_str(), "wb");
        if (!out || !syncWrite(out, suffix) ||
            rename(stage.c_str(), documentPath(file).c_str())) return Result::failed;
        return Result::saved;
    }
    if (exists(workPath(file, ".bak")) || exists(workPath(file, ".tmp")) ||
        exists(workPath(file, ".txn")) || !prepare(file, prefix, suffix)) return Result::failed;
    return replay(file);
}

inline bool recover() {
    if (!ensureDirectory(directory) || !ensureDirectory(workDirectory)) {
        return false;
    }
    DIR* entries = opendir(workDirectory);
    if (!entries) {
        return failRecovery("open recovery");
    }
    std::vector<std::string> documents;
    for (;;) {
        errno = 0;
        const auto* entry = readdir(entries);
        if (!entry) {
            const int readError = errno;
            const int closeResult = closedir(entries);
            if (readError) {
                return failRecovery("read recovery", readError);
            }
            if (closeResult != 0) {
                return failRecovery("close recovery");
            }
            break;
        }
        std::string name = entry->d_name;
        if (name.size() > 8 && (name.compare(name.size() - 8, 8, ".gpx.txn") == 0 ||
                                name.compare(name.size() - 8, 8, ".gpx.bak") == 0 ||
                                name.compare(name.size() - 8, 8, ".gpx.tmp") == 0)) {
            documents.push_back(name.substr(0, name.size() - 4));
        }
    }

    for (const auto& name : documents) {
        struct stat txn {};
        if (stat(workPath(name, ".txn").c_str(), &txn) == 0) {
            const auto result = replay(name);
            if (result == Result::cleanupFailed) return failRecovery("journal cleanup");
            if (result == Result::failed) return failRecovery("repair GPX", EIO);
            continue;
        }
        if (errno != ENOENT) return failRecovery("stat journal");
        const auto destination = documentPath(name);
        const auto backup = workPath(name, ".bak");
        const auto stage = workPath(name, ".tmp");
        // If a rename was interrupted, both directory entries may survive.
        // Keep ambiguous sidecars intact so recovery never frees shared clusters.
        struct stat info {};
        if (stat(destination.c_str(), &info) == 0) {
            continue;
        }
        if (errno != ENOENT) {
            return failRecovery("stat track");
        }
        if (rename(backup.c_str(), destination.c_str()) != 0 && errno != ENOENT) {
            return failRecovery("restore backup");
        }
        if (unlink(stage.c_str()) != 0 && errno != ENOENT) {
            return failRecovery("remove temp");
        }
    }
    return true;
}

}  // namespace gpxStore
