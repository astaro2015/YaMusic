#include "PlayerAccentService.h"
#include "../Yandex/Catalog/CoverArtUrl.h"
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include "../Yandex/ReplySlot.h"
#include "../Yandex/BoundedReply.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <algorithm>
#include <utility>
#include <atomic>
#include <QThreadPool>

namespace {
constexpr qsizetype maxBytes = 2 * 1024 * 1024;
const QColor defaultAccent("#7C4DFF");
// Separate budget for payload and estimated image working set, not a RSS limit.
ByteBudget &accentDecodeBudget() { static ByteBudget budget(160ULL * 1024 * 1024); return budget; }
constexpr std::size_t decodeReservation = 160ULL * 1024 * 1024;

struct ColorAverage {
  int red = 0, green = 0, blue = 0, weight = 0;

  void add(const QColor &pixel) {
    const int alpha = pixel.alpha();
    red += pixel.red() * alpha;
    green += pixel.green() * alpha;
    blue += pixel.blue() * alpha;
    weight += alpha;
  }

  QColor color() const {
    if (!weight) return {};
    return QColor(red / weight, green / weight, blue / weight).lighter(115);
  }
};
}
struct PlayerAccentService::DecodeWork {
  quint64 generation = 0;
  QString uri;
  QColor color;
  std::atomic<bool> cancelled{false};
  std::atomic<bool> ready{false};
};

PlayerAccentService::PlayerAccentService(QObject *parent)
    : QObject(parent), m_networkManager(new QNetworkAccessManager(this)),
      m_accentColor(defaultAccent) {
  m_decodeTimer.setInterval(25);
  connect(&m_decodeTimer, &QTimer::timeout, this, &PlayerAccentService::finishDecode);
}

PlayerAccentService::~PlayerAccentService() {
  m_decodeTimer.stop();
  if (m_decode) m_decode->cancelled.store(true, std::memory_order_release);
  if (m_coverReply) disconnect(m_coverReply.data(), nullptr, this, nullptr);
  ReplySlot::cancel(m_coverReply);
}

void PlayerAccentService::applyColor(const QColor &color) {
  if (color.isValid() && color != m_accentColor) {
    m_accentColor = color;
    emit accentColorChanged();
  }
}

QColor PlayerAccentService::accentColor() const {
  return m_accentColor;
}

void PlayerAccentService::updateForCover(const QString &coverUri) {
  const QString uri = coverUri.trimmed();

  if (uri == m_currentCoverUri && (uri.isEmpty() || m_coverReply || m_decode || m_cache.contains(uri))) return;
  m_currentCoverUri = uri;
  ++m_generation;
  ReplySlot::cancel(m_coverReply);
  if (m_decode) m_decode->cancelled.store(true, std::memory_order_release);
  if (uri.isEmpty()) { applyColor(defaultAccent); return; }
  if (const auto *cached = m_cache.object(uri)) { applyColor(*cached); return; }
  // Coalesce to the latest URI. Keep a cancelled worker's slot until it exits.
  if (!m_decode) startCoverRequest();
}

void PlayerAccentService::startCoverRequest() {
  if (m_decode || m_coverReply || m_currentCoverUri.isEmpty()) return;
  const auto uri = m_currentCoverUri;
  const auto generation = m_generation;
  if (const auto *cached = m_cache.object(uri)) { applyColor(*cached); return; }

  const QUrl url = CoverArtUrl::resolve(uri, QStringLiteral("100x100"));
  if (url.isEmpty()) {
    applyColor(defaultAccent);
    return;
  }

  QNetworkRequest request(url);

  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::NoLessSafeRedirectPolicy);
  request.setTransferTimeout(10000);
  QNetworkReply *reply = m_networkManager->get(request);

  if (reply == nullptr) {
    applyColor(defaultAccent);
    return;
  }

  m_coverReply = boundedReply(reply, maxBytes, 30000);
  const auto finish = [this, reply, uri, generation]() {
    if (reply != m_coverReply) { reply->deleteLater(); return; }
    m_coverReply.clear();
    auto data = boundedSuccessfulBody(reply);
    reply->deleteLater();
    if (generation != m_generation || m_decode) return;
    if (!data || data->isEmpty()) {
      applyColor(defaultAccent);
      return;
    }
    // The reply's reservation expires on deletion. Retain the compressed bytes
    // and a conservative decoded-image working-set reservation independently.
    auto payloadLease = wholeReplyBudget().acquire(static_cast<std::size_t>(data->size()));
    auto imageLease = accentDecodeBudget().acquire(decodeReservation);
    if (!payloadLease || !imageLease) {
      applyColor(defaultAccent);
      return;
    }
    auto job = std::make_shared<DecodeWork>();
    job->generation = generation;
    job->uri = uri;
    m_decode = job;
    QThreadPool::globalInstance()->start([job, bytes=std::move(*data),
        payloadLease=std::move(payloadLease), imageLease=std::move(imageLease)]() mutable {
      try {
        if (!job->cancelled.load(std::memory_order_acquire))
          job->color = calculateDominantColor(bytes);
      } catch (...) { job->color = QColor(); }
      // Do not access any QObject here. Release buffers before publishing readiness.
      bytes = QByteArray();
      payloadLease.reset(); imageLease.reset();
      job->ready.store(true, std::memory_order_release);
    });
    m_decodeTimer.start();
  };
  connect(reply, &QNetworkReply::finished, this, finish);
  if (reply->isFinished()) finish();
}

void PlayerAccentService::finishDecode() {
  auto job = m_decode;
  if (!job || !job->ready.load(std::memory_order_acquire)) return;
  m_decodeTimer.stop();
  m_decode.reset();
  const bool current = job->generation == m_generation && job->uri == m_currentCoverUri;
  if (!current) {
    startCoverRequest();
  } else if (job->color.isValid()) {
    m_cache.insert(job->uri, new QColor(job->color));
    applyColor(job->color);
  } else {
    applyColor(defaultAccent);
  }
}

QColor PlayerAccentService::calculateDominantColor(const QByteArray &data) {
  QBuffer buffer;
  buffer.setData(data);
  if (!buffer.open(QIODevice::ReadOnly)) return {};
  QImageReader reader(&buffer);
  reader.setDecideFormatFromContent(true);
  const auto format = reader.format().toLower();
  if (format != "jpg" && format != "jpeg" && format != "png" && format != "webp") return {};
  const QSize size = reader.size();
  if (!size.isValid() || size.width() <= 0 || size.height() <= 0 || size.width() > 4096 || size.height() > 4096 ||
      qint64(size.width()) * size.height() > 4096LL * 4096) return {};
  reader.setScaledSize(QSize(32, 32));
  QImage image = reader.read();
  if (image.isNull()) return {};

  image = image.scaled(32, 32, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  image = image.convertToFormat(QImage::Format_ARGB32);
  ColorAverage colors;
  ColorAverage extremes;

  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const QColor pixel = image.pixelColor(x, y);
      if (pixel.alpha() == 0) continue;
      const int maxChannel = std::max({pixel.red(), pixel.green(), pixel.blue()});
      const int minChannel = std::min({pixel.red(), pixel.green(), pixel.blue()});
      if (maxChannel < 20 || minChannel > 238) {
        extremes.add(pixel);
      } else {
        colors.add(pixel);
      }
    }
  }

  return colors.weight ? colors.color() : extremes.color();
}
