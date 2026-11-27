#pragma once
#include "../../Core/PortablePaths.h"
#include <QDateTime>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>
#include <QRegularExpression>
#include <QMutex>
#include <QUuid>

namespace LosslessDiagnostics {
inline QString path() { return QDir(PortablePaths::root()).filePath(QStringLiteral("YaMusic-lossless.log")); }
inline QString field(const QString &value) {
  const auto safe = value.startsWith('{') && value.endsWith('}') ? value.mid(1, value.size()-2) : value;
  static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9_:-]{1,48}$"));
  return allowed.match(safe).hasMatch() ? safe : QStringLiteral("unknown");
}
inline void append(const QString &line) {
  static QMutex mutex;
  QMutexLocker lock(&mutex);
  QFile f(path());
  if (f.size() > 256 * 1024) {
    const QString previous = path() + QStringLiteral(".1");
    if (QFile::exists(previous) && !QFile::remove(previous)) return;
    if (!QFile::rename(path(), previous)) return;
  }
  if (f.open(QIODevice::WriteOnly | QIODevice::Append)) {
    f.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
             + QLatin1Char(' ') + line + QLatin1Char('\n')).toUtf8());
  }
}
}
