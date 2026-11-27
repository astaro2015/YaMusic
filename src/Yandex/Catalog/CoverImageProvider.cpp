#include "../BoundedReply.h"
#include "CoverImageProvider.h"
#include <QCryptographicHash>
#include <QImageReader>
#include <QBuffer>
#include <QCache>
#include <QSaveFile>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QUrl>

namespace {
constexpr auto kCirclePrefix = "circle/";
// Reject oversized headers before decompression; limit decoded cover size.
// This is an image-level guard, not an aggregate decoder-memory bound.
QImage readBoundedCover(QIODevice *device) {
  QImageReader reader(device);
  reader.setDecideFormatFromContent(true);
  const auto format = reader.format().toLower();
  if (format != "jpg" && format != "jpeg" && format != "png" && format != "webp") return {};
  const auto size = reader.size();
  if (size.width() <= 0 || size.height() <= 0 ||
      qint64(size.width()) * size.height() > 16LL * 1024 * 1024) return {};
  if (size.width() > 2048 || size.height() > 2048)
    reader.setScaledSize(size.scaled(2048, 2048, Qt::KeepAspectRatio));
  return reader.read();
}

// Кэш обложек: память (QHash) + диск (CacheLocation).
// Храним СЫРОЕ изображение по ключу URL — до круговой
// обрезки, поэтому одна запись обслуживает и обычные,
// и круглые запросы одного и того же арта.
// Кэш защищён мьютексом: QQuickAsyncImageProvider
// вызывает requestImageResponse в рабочих потоках.
class CoverCache {
public:
  static CoverCache &instance() {
    static CoverCache cache;
    return cache;
  }

  // Пытается достать сырое изображение из памяти или с диска.
  // Возвращает null-QImage при промахе.
  QImage find(const QString &url) {
    QMutexLocker locker(&m_mutex);
    if (const auto *image = m_memory.object(url)) return *image;
    const QString path = filePathFor(url);
    QFile file(path);

    if (!file.open(QIODevice::ReadOnly)) {
      return {};
    }
    if (file.size() > 16 * 1024 * 1024) return {};
    const auto image = readBoundedCover(&file);
    if (image.isNull()) return {};
    remember(url, image);
    return image;
  }

  void store(const QString &url, const QImage &image) {
    if (image.isNull()) {
      return;
    }
    QMutexLocker locker(&m_mutex);
    remember(url, image);
    const QString path = filePathFor(url);
    QDir().mkpath(QFileInfo(path).absolutePath());

    // Записываем побайтово, чтобы не тянуть PNG-энкодер
    // на каждый кадр; читается через image.loadFromData.
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && image.save(&file, "PNG")) file.commit();
  }

private:
  void remember(const QString &url, const QImage &image) {
    const auto bytes = image.sizeInBytes();
    if (bytes > 0 && bytes <= m_memory.maxCost())
      m_memory.insert(url, new QImage(image), bytes);
  }
  QString filePathFor(const QString &url) const {
    const QByteArray hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1);
    return QDir(m_cacheDir).filePath(QString::fromLatin1(hash.toHex()) + ".png");
  }

  CoverCache() {
    m_cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/covers";
    QDir().mkpath(m_cacheDir);
  }

  QMutex m_mutex;
  QCache<QString, QImage> m_memory{32 * 1024 * 1024};
  QString m_cacheDir;
};

} // namespace

CoverImageResponse::CoverImageResponse(const QString &url, const QSize &requestedSize,
                                       bool circular)
    : m_url(url), m_requestedSize(requestedSize), m_circular(circular) {
  QTimer::singleShot(0, this, [this]() { if (!m_cancelled) load(); });
}

QQuickTextureFactory *CoverImageResponse::textureFactory() const {
  if (m_image.isNull()) {
    return nullptr;
  }
  return QQuickTextureFactory::textureFactoryForImage(m_image);
}

void CoverImageResponse::cancel() {
  // Qt Quick may call from another thread; keep network objects on their owner thread.
  QMetaObject::invokeMethod(this, [this]() {
    if (m_finished || m_cancelled) return;
    m_cancelled = true;
    if (m_reply) m_reply->abort();
    else complete();
  }, Qt::QueuedConnection);
}

void CoverImageResponse::complete() {
  if (m_finished) return;
  m_finished = true;
  emit finished();
}

// TODO(YM-2250): загружать изображение через кэширующий QNetworkDiskCache,
// чтобы сетевые запросы обложек не дублировались между провайдерами.
QImage CoverImageResponse::makeCircular(const QImage &image) const {
  if (image.isNull()) {
    return {};
  }
  // Сначала приводим изображение к квадрату: берём меньшую сторону,
  // чтобы круг всегда целиком помещался внутри исходной обложки.
  const int side = qMin(image.width(), image.height());

  if (side <= 0) {
    return {};
  }
  const int x = (image.width() - side) / 2;
  const int y = (image.height() - side) / 2;
  QImage square = image.copy(x, y, side, side);

  if (square.isNull()) {
    return {};
  }
  // Масштабируем под запрошенный размер, если он задан.
  QSize targetSize = square.size();

  if (m_requestedSize.width() > 0 && m_requestedSize.height() > 0) {
    const int target = qMin(2048, qMin(m_requestedSize.width(), m_requestedSize.height()));

    if (target > 0) {
      targetSize = QSize(target, target);
    }
  }
  if (square.size() != targetSize) {
    square = square.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }
  // Создаём прозрачное ARGB-изображение.
  QImage result(square.size(), QImage::Format_ARGB32_Premultiplied);
  result.fill(Qt::transparent);

  // Рисуем обложку через круговой путь обрезки.
  QPainter painter(&result);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  const QRectF targetRect(0, 0, result.width(), result.height());
  const qreal radius = qMin(targetRect.width(), targetRect.height()) / 2.0;
  QPainterPath path;
  path.addEllipse(targetRect.center(), radius, radius);
  painter.setClipPath(path);
  painter.drawImage(targetRect, square);
  painter.end();
  return result;
}

void CoverImageResponse::load() {
  if (m_url.isEmpty()) {
    complete();
    return;
  }
  // 1) Пытаемся достать из кэша (память + диск).
  const QImage cached = CoverCache::instance().find(m_url);

  if (!cached.isNull()) {
    m_image = m_circular ? makeCircular(cached) : cached;
    complete();
    return;
  }
  // 2) Промах — сетевой запрос.
  auto *networkManager = new QNetworkAccessManager(this);
  QNetworkRequest request{QUrl(m_url)};
  request.setTransferTimeout(30000);
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("YaMusic/1.0 (Qt)"));
  request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
  QNetworkReply *reply = boundedReply(networkManager->get(request), 16LL*1024*1024, 60000);
  m_reply = reply;
  connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
    constexpr qsizetype limit = 16 * 1024 * 1024;
    if (reply->bytesAvailable() > limit - m_data.size()) { reply->abort(); return; }
    m_data += boundedReadAll(reply);
  });

  QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, networkManager]() {
    m_reply.clear();
    if (m_cancelled || boundedReplyError(reply) != QNetworkReply::NoError ||
        reply->bytesAvailable() > 16 * 1024 * 1024 - m_data.size()) {
      m_data.clear();
      reply->deleteLater();
      networkManager->deleteLater();
      complete();
      return;
    }
    m_data += boundedReadAll(reply);
    if (boundedReplyError(reply) != QNetworkReply::NoError) {
      m_data.clear(); reply->deleteLater(); networkManager->deleteLater(); complete(); return;
    }
    QImage image;
    {
      QBuffer buffer(&m_data);
      if (buffer.open(QIODevice::ReadOnly)) image = readBoundedCover(&buffer);
    }
    m_data.clear();
    if (image.isNull()) {
      reply->deleteLater();
      networkManager->deleteLater();
      complete();
      return;
    }
    // Сохраняем сырое изображение в кэш —
    // и для обычных, и для круглых запросов.
    CoverCache::instance().store(m_url, image);
    m_image = m_circular ? makeCircular(image) : image;

    if (m_image.isNull()) {
      reply->deleteLater();
      networkManager->deleteLater();
      complete();
      return;
    }
    reply->deleteLater();
    networkManager->deleteLater();
    complete();
  });
}

CoverImageProvider::CoverImageProvider() : QQuickAsyncImageProvider() {}

QQuickImageResponse *CoverImageProvider::requestImageResponse(const QString &id,
                                                              const QSize &requestedSize) {
  const bool circular = isCircularRequest(id);
  const QString cleanId = stripRequestPrefix(id);
  const QString url = createUrl(cleanId);
  return new CoverImageResponse(url, requestedSize, circular);
}

bool CoverImageProvider::isCircularRequest(const QString &id) const {
  return id.startsWith(QString::fromLatin1(kCirclePrefix));
}

QString CoverImageProvider::stripRequestPrefix(QString id) const {
  const QString prefix = QString::fromLatin1(kCirclePrefix);

  if (id.startsWith(prefix)) {
    id.remove(0, prefix.size());
  }
  return id;
}

QString CoverImageProvider::createUrl(QString uri) const {
  if (uri.isEmpty()) {
    return {};
  }
  // QML может передать avatars.yandex.net/.../%%
  // в виде avatars.yandex.net/.../%25%25 —
  // сначала раскодируем процентное экранирование.
  QString normalized = QUrl::fromPercentEncoding(uri.toUtf8());
  normalized = normalized.trimmed();

  // Яндекс Музыка использует %% как плейсхолдер размера картинки.
  normalized.replace("%%", "200x200");

  // Также обрабатываем закодированную форму на случай,
  // если сюда пришло значение без декодирования выше.
  normalized.replace("%25%25", "200x200");

  if (normalized.startsWith("http://") || normalized.startsWith("https://")) {
    return normalized;
  }
  return QStringLiteral("https://") + normalized;
}