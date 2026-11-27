#pragma once
#include <cstdint>
#include <optional>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

// File identity and change time, not an integrity hash or an open-file lease.
// A subsequent path-based open can still race an external writer.
namespace CacheFileStamp {
struct Stamp {
    std::uint64_t volume, identity, change, fraction;
    bool operator==(const Stamp &) const = default;
};
#ifdef _WIN32
inline std::optional<Stamp> read(const wchar_t *path) {
    const HANDLE handle = CreateFileW(path, FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return std::nullopt;
    BY_HANDLE_FILE_INFORMATION id{};
    FILE_BASIC_INFO basic{};
    const bool ok = GetFileInformationByHandle(handle, &id) &&
        GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) &&
        !(id.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        basic.ChangeTime.QuadPart > 0;
    CloseHandle(handle);
    if (!ok) return std::nullopt;
    return Stamp{std::uint64_t(id.dwVolumeSerialNumber),
        (std::uint64_t(id.nFileIndexHigh) << 32) | id.nFileIndexLow,
        std::uint64_t(basic.ChangeTime.QuadPart), 0};
}
#else
inline std::optional<Stamp> read(const char *path) {
    struct stat st{};
    if (::lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) return std::nullopt;
#ifdef __APPLE__
    const auto change = st.st_ctimespec;
#else
    const auto change = st.st_ctim;
#endif
    return Stamp{std::uint64_t(st.st_dev), std::uint64_t(st.st_ino),
        std::uint64_t(change.tv_sec), std::uint64_t(change.tv_nsec)};
}
#endif
}
