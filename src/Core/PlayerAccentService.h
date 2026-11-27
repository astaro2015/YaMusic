#pragma once

#include <QColor>
#include <QCache>
#include <QPointer>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QTimer>
#include <memory>

class QNetworkAccessManager;

class PlayerAccentService : public QObject {
  Q_OBJECT

  Q_PROPERTY(QColor accentColor READ accentColor NOTIFY accentColorChanged)

public:
  explicit PlayerAccentService(QObject *parent = nullptr);

  ~PlayerAccentService() override;
  QColor accentColor() const;

  Q_INVOKABLE void updateForCover(const QString &coverUri);

signals:

  void accentColorChanged();

private:
  static QColor calculateDominantColor(const QByteArray &data);
  void startCoverRequest();
  void finishDecode();
  void applyColor(const QColor &color);
  struct DecodeWork;
  std::shared_ptr<DecodeWork> m_decode;
  QTimer m_decodeTimer;
  quint64 m_generation = 0;

  QString createUrl(QString uri) const;

private:
  QNetworkAccessManager *m_networkManager = nullptr;

  QCache<QString, QColor> m_cache{256};
  QPointer<QNetworkReply> m_coverReply;

  QColor m_accentColor;

  QString m_currentCoverUri;
};