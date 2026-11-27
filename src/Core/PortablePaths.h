#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace PortablePaths {
// In a grouped Windows deployment, keep diagnostics beside the public launcher.
// A normal CMake build or older flat installation keeps its original location.
inline QString root() {
    const QDir bin(QCoreApplication::applicationDirPath());
#ifdef Q_OS_WIN
    if (bin.dirName().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0 &&
        QFileInfo(bin.filePath(QStringLiteral(".yamusic-layout"))).isFile()) {
        QDir parent(bin);
        if (parent.cdUp() && parent.dirName().compare(QStringLiteral("runtime"), Qt::CaseInsensitive) == 0 &&
            parent.cdUp() && QFileInfo(parent.filePath(QStringLiteral("YaMusic.exe"))).isFile())
            return parent.absolutePath();
    }
#endif
    return bin.absolutePath();
}
}
