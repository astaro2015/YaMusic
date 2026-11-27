#pragma once
#include "../Models/Track.h"
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QTemporaryDir>
#include <QFile>
#include <QUrl>
#include <QStringList>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class TrackService;

class DownloadService : public QObject {
  Q_OBJECT
  Q_PROPERTY(int state READ state NOTIFY stateChanged)
  Q_PROPERTY(double progress READ progress NOTIFY stateChanged)
  Q_PROPERTY(QString activeTrackId READ activeTrackId NOTIFY stateChanged)
  Q_PROPERTY(int queuedCount READ queuedCount NOTIFY stateChanged)
  Q_PROPERTY(QString status READ status NOTIFY stateChanged)
  Q_PROPERTY(QString directory READ directory WRITE setDirectory NOTIFY preferencesChanged)
  Q_PROPERTY(QString quality READ quality WRITE setQuality NOTIFY preferencesChanged)
  Q_PROPERTY(bool embedCover READ embedCover WRITE setEmbedCover NOTIFY preferencesChanged)
  Q_PROPERTY(bool writeMetadata READ writeMetadata WRITE setWriteMetadata NOTIFY preferencesChanged)
  Q_PROPERTY(bool verifyAudio READ verifyAudio WRITE setVerifyAudio NOTIFY preferencesChanged)
public:
  enum DownloadState { Idle = 0, Downloading, Done, Error };
  Q_ENUM(DownloadState)
  explicit DownloadService(TrackService *, QObject *parent = nullptr);
  ~DownloadService() override;
  DownloadState state() const { return m_state; }
  double progress() const { return m_progress; }
  QString activeTrackId() const { return m_job.track.id; }
  int queuedCount() const { return m_queue.size(); }
  QString status() const { return m_status; }
  QString directory() const { return m_directory; }
  QString quality() const { return m_quality; }
  bool embedCover() const { return m_embedCover; }
  bool writeMetadata() const { return m_writeMetadata; }
  bool verifyAudio() const { return m_verifyAudio; }
  void setDirectory(const QString &);
  void setQuality(const QString &);
  void setEmbedCover(bool);
  void setWriteMetadata(bool);
  void setVerifyAudio(bool);
  Q_INVOKABLE void setDirectoryUrl(const QUrl &url);
  Q_INVOKABLE void openDirectory();
  Q_INVOKABLE void clearQueue();
  void downloadCurrentTrack(const Track &track);
signals:
  void stateChanged();
  void preferencesChanged();
  void statusChanged(const QString &message);
private:
  struct Job { Track track; QString directory, quality; bool cover = true, tags = true, verify = true; };
  void startNext();
  void requestStream(const QString &quality);
  void downloadAudio(const QString &url, const QString &codec);
  void inspectInput();
  void downloadCover();
  void remux();
  void inspectOutput();
  void publish();
  void finish(bool ok, const QString &message);
  void notify(const QString &message);
  void runTool(const QString &tool, const QStringList &args, std::function<void(const QByteArray &)> done);
  QString toolPath(const QString &name) const;
  QString uniqueDestination() const;
  TrackService *m_trackService;
  QNetworkAccessManager *m_network;
  QPointer<QNetworkReply> m_reply;
  QPointer<QProcess> m_process;
  QQueue<Job> m_queue;
  Job m_job;
  std::unique_ptr<QTemporaryDir> m_temp;
  QFile m_input;
  QString m_requestId, m_requestedQuality, m_codec, m_extension, m_status, m_directory, m_quality;
  QString m_inputPath, m_outputPath, m_coverPath;
  bool m_embedCover = true, m_writeMetadata = true, m_verifyAudio = true;
  bool m_fallback = false;
  double m_progress = 0.0, m_duration = 0.0;
  DownloadState m_state = Idle;
};
