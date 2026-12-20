#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>
#ifdef ERROR
#undef ERROR
#endif
#ifdef TRANSPARENT
#undef TRANSPARENT
#endif
#ifdef NEAR
#undef NEAR
#endif
#ifdef FAR
#undef FAR
#endif
#else
#include <sys/stat.h>
#include <cerrno>
#include <unistd.h>
#endif

namespace preview {

inline constexpr const char* ModuleSuffix =
#ifdef _WIN32
    ".dll";
#else
    ".so";
#endif

inline QString backendModulePath(const QString& name) {
    return QCoreApplication::applicationDirPath() + "/asset-preview-" + name + QLatin1String(ModuleSuffix);
}

inline bool isNamedPipePath(const QString& path) {
#ifdef _WIN32
    return path.startsWith(QLatin1String("\\\\.\\pipe\\"), Qt::CaseInsensitive);
#else
    (void)path;
    return false;
#endif
}

inline bool isPrivateRegularFile(const QString& path) {
#ifdef _WIN32
    const auto wide = path.toStdWString();
    const DWORD attrs = ::GetFileAttributesW(wide.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    HANDLE handle = ::CreateFileW(wide.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    const BOOL ok = ::GetFileInformationByHandle(handle, &info);
    ::CloseHandle(handle);
    return ok && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        info.nNumberOfLinks == 1;
#else
    struct stat info{};
    return ::lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISREG(info.st_mode) &&
        info.st_uid == ::geteuid() && info.st_nlink == 1;
#endif
}

inline bool isPrivateDirectory(const QString& path) {
#ifdef _WIN32
    const auto wide = path.toStdWString();
    const DWORD attrs = ::GetFileAttributesW(wide.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat info{};
    return ::lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISDIR(info.st_mode) &&
        info.st_uid == ::geteuid() && !(info.st_mode & 0077);
#endif
}

inline bool ensurePrivateDirectory(const QString& path) {
#ifdef _WIN32
    const auto wide = path.toStdWString();
    if (::GetFileAttributesW(wide.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (!QDir().mkpath(path)) return false;
    }
    return isPrivateDirectory(path);
#else
    struct stat info{};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0) {
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
            (::mkdir(QFile::encodeName(path).constData(), 0700) != 0 && errno!=EEXIST)) return false;
    }
    return isPrivateDirectory(path);
#endif
}

#ifndef _WIN32
inline timespec modifiedTime(const struct stat& s) {
#ifdef Q_OS_DARWIN
    return s.st_mtimespec;
#else
    return s.st_mtim;
#endif
}
inline timespec changedTime(const struct stat& s) {
#ifdef Q_OS_DARWIN
    return s.st_ctimespec;
#else
    return s.st_ctim;
#endif
}
inline QString fileStamp(const struct stat& s) {
    const auto modified=modifiedTime(s), changed=changedTime(s);
    return QString("%1:%2:%3:%4:%5:%6:%7:%8").arg(s.st_dev).arg(s.st_ino).arg(s.st_size)
        .arg(modified.tv_sec).arg(modified.tv_nsec).arg(changed.tv_sec).arg(changed.tv_nsec).arg(s.st_mode);
}
#endif

inline QString fileStamp(const QString& path) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!::GetFileAttributesExW(path.toStdWString().c_str(), GetFileExInfoStandard, &data)) return "missing";
    const quint64 size = (quint64(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    const quint64 writeTime = (quint64(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    const quint64 createTime = (quint64(data.ftCreationTime.dwHighDateTime) << 32) | data.ftCreationTime.dwLowDateTime;
    return QString("%1:%2:%3:%4").arg(size).arg(writeTime).arg(createTime).arg(data.dwFileAttributes);
#else
    struct stat s{};
    if (::stat(QFile::encodeName(path).constData(), &s)) return "missing";
    return fileStamp(s);
#endif
}

}
