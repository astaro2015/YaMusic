#pragma once
#include <QProcess>
#include <QByteArray>

namespace ProcessReadLimits {
// Limits the application's copy, not QProcess's internal OS/Qt pipe buffers.
// A false result must cause rejection/termination, never parsing of a prefix.
[[nodiscard]] inline qint64 available(QProcess &process, QProcess::ProcessChannel channel) {
  const auto previous = process.readChannel();
  process.setReadChannel(channel);
  const auto bytes = process.bytesAvailable();
  process.setReadChannel(previous);
  return bytes;
}
[[nodiscard]] inline bool append(QProcess &process, QProcess::ProcessChannel channel,
                                 QByteArray &output, qint64 limit) {
  if (limit < 0 || output.size() > limit) return false;
  const auto previous = process.readChannel();
  process.setReadChannel(channel);
  const auto bytes = process.bytesAvailable();
  bool ok = bytes >= 0 && bytes <= limit - output.size();
  if (ok && bytes > 0) {
    const auto chunk = process.read(bytes);
    ok = chunk.size() == bytes;
    if (ok) output.append(chunk);
  }
  process.setReadChannel(previous);
  return ok;
}
}
