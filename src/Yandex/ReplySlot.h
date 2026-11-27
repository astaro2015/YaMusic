#pragma once
#include <QNetworkReply>
#include <QPointer>

namespace ReplySlot {
// Clear ownership first: abort() may emit finished synchronously.
inline void cancel(QPointer<QNetworkReply> &slot) {
  QPointer<QNetworkReply> previous = slot;
  slot.clear();
  if (!previous) return;
  if (!previous->isFinished()) previous->abort();
  if (previous) previous->deleteLater();
}
}
