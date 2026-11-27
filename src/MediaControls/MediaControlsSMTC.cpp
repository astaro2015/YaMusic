#include "MediaControlsSMTC.h"

#ifdef Q_OS_WIN

#ifndef YAMUSIC_HAS_CPPWINRT

// MinGW: register standard global media keys with the GUI event dispatcher.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QDebug>
#include <array>

class MediaControlsSMTC::Impl final : public QAbstractNativeEventFilter {
public:
  explicit Impl(MediaControlsSMTC *owner) : m_owner(owner) {}
  ~Impl() override { disable(); }
  void enable() {
    if (m_installed || !QCoreApplication::instance()) return;
    QCoreApplication::instance()->installNativeEventFilter(this);
    m_installed = true;
    for (auto &key : m_keys) {
      key.registered = RegisterHotKey(nullptr, key.id, MOD_NOREPEAT, key.vk) != FALSE;
      if (!key.registered) qWarning("Media keys: VK 0x%X unavailable (Win32 %lu)",
                                   key.vk, static_cast<unsigned long>(GetLastError()));
    }
  }
  void disable() {
    for (auto &key : m_keys) {
      if (key.registered) UnregisterHotKey(nullptr, key.id);
      key.registered = false;
    }
    if (m_installed && QCoreApplication::instance())
      QCoreApplication::instance()->removeNativeEventFilter(this);
    m_installed = false;
  }
  bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override {
    if (!m_installed || !message ||
        (type != "windows_dispatcher_MSG" && type != "windows_generic_MSG")) return false;
    const auto *msg = static_cast<const MSG *>(message);
    if (msg->message != WM_HOTKEY || msg->hwnd != nullptr) return false;
    for (const auto &key : m_keys) {
      if (!key.registered || msg->wParam != static_cast<WPARAM>(key.id) ||
          HIWORD(msg->lParam) != key.vk) continue;
      if (result) *result = 0;
      // Queue to the owner, not to this native filter. No playback operation
      // runs inside Windows message dispatch; disabling also cancels delivery.
      const auto action = key.action;
      const auto epoch = m_epoch;
      auto *owner = m_owner;
      QMetaObject::invokeMethod(owner, [owner, action, epoch]() {
        if (owner->isEnabled() && owner->d->m_epoch == epoch) (owner->*action)();
      }, Qt::QueuedConnection);
      return true;
    }
    return false;
  }
  void setEnabled(bool enabled) { ++m_epoch; if (enabled) enable(); else disable(); }
private:
  using Action = void (SystemMediaControls::*)();
  struct Key { int id; UINT vk; Action action; bool registered = false; };
  std::array<Key, 4> m_keys{{
    {0x5940, VK_MEDIA_PLAY_PAUSE, &SystemMediaControls::togglePlayPauseRequested},
    {0x5941, VK_MEDIA_NEXT_TRACK, &SystemMediaControls::nextRequested},
    {0x5942, VK_MEDIA_PREV_TRACK, &SystemMediaControls::previousRequested},
    {0x5943, VK_MEDIA_STOP, &SystemMediaControls::stopRequested}
  }};
  MediaControlsSMTC *m_owner;
  bool m_installed = false;
  quint64 m_epoch = 0;
};

MediaControlsSMTC::MediaControlsSMTC(QObject *parent) : SystemMediaControls(parent), d(new Impl(this)) {}
MediaControlsSMTC::~MediaControlsSMTC() { setEnabled(false); delete d; }
void MediaControlsSMTC::platformSetEnabled(bool enabled) { d->setEnabled(enabled); }
void MediaControlsSMTC::platformSetMetadata(const Metadata &) {}
void MediaControlsSMTC::platformSetPlaybackStatus(PlaybackStatus) {}
void MediaControlsSMTC::platformSetPosition(qint64) {}
void MediaControlsSMTC::platformSetDuration(qint64) {}

#else

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.SystemMediaTransportControls.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>

// GetForWindow для Win32-приложений: GetForCurrentView() рассчитан на UWP
// и в обычном desktop-окне не работает.
#include <systemmediatransportcontrolsinterop.h>

#include <QDebug>

using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::Media;
using namespace Windows::Media::SystemMediaTransportControls;

class MediaControlsSMTC::Impl {
public:
  explicit Impl(MediaControlsSMTC *owner) : m_owner(owner) {}

  // SMTC создаётся для конкретного окна приложения. Окно появляется
  // после конструктора PlaybackController, поэтому создание ленивое:
  // первая попытка может не найти HWND, следующие — найдут.
  bool ensureControls() {
    if (m_controls) return true;

    const HWND hwnd = findAppWindow();
    if (hwnd == nullptr) return false;

    try {
      auto interop =
          winrt::get_activation_factory<SystemMediaTransportControls,
                                        ISystemMediaTransportControlsInterop>();

      SystemMediaTransportControls controls{nullptr};
      winrt::check_hresult(interop->GetForWindow(
          hwnd, winrt::guid_of<SystemMediaTransportControls>(),
          winrt::put_abi(controls)));

      m_controls = controls;
    } catch (const winrt::hresult_error &error) {
      qWarning("SMTC: cannot create controls (0x%08X)",
               static_cast<unsigned>(error.code()));
      return false;
    }

    return m_controls != nullptr;
  }

  // Идемпотентно: подключает обработчики, когда окно уже создано.
  // На старте окна может ещё не быть, поэтому вызывается не только из
  // platformSetEnabled, но и при каждом обновлении метаданных/статуса.
  void connectCommands() {
    if (m_tokenSet || !ensureControls()) return;

    MediaControlsSMTC *owner = m_owner;
    m_controls.IsPlayEnabled(true);
    m_controls.IsPauseEnabled(true);
    m_controls.IsNextEnabled(true);
    m_controls.IsPreviousEnabled(true);
    m_controls.IsStopEnabled(true);
    m_controls.IsEnabled(true);

    m_buttonToken = m_controls.ButtonPressed(
        [owner](const SystemMediaTransportControls &,
                const SystemMediaTransportControlsButtonPressedEventArgs &args) {
          switch (args.Button()) {
          case SystemMediaTransportControlsButton::Play:
            QMetaObject::invokeMethod(owner, [owner]() { Q_EMIT owner->playRequested(); });
            break;
          case SystemMediaTransportControlsButton::Pause:
            QMetaObject::invokeMethod(owner, [owner]() { Q_EMIT owner->pauseRequested(); });
            break;
          case SystemMediaTransportControlsButton::Next:
            QMetaObject::invokeMethod(owner, [owner]() { Q_EMIT owner->nextRequested(); });
            break;
          case SystemMediaTransportControlsButton::Previous:
            QMetaObject::invokeMethod(owner, [owner]() { Q_EMIT owner->previousRequested(); });
            break;
          case SystemMediaTransportControlsButton::Stop:
            QMetaObject::invokeMethod(owner, [owner]() { Q_EMIT owner->stopRequested(); });
            break;
          }
        });

    m_positionToken = m_controls.PlaybackPositionChangeRequested(
        [owner](const SystemMediaTransportControls &,
                const PlaybackPositionChangeRequestedEventArgs &args) {
          const auto pos = args.RequestedPlaybackPosition();
          const qint64 ms = pos.duration() / 10000; // 100нс → мс
          QMetaObject::invokeMethod(owner, [owner, ms]() { Q_EMIT owner->seekRequested(ms); });
        });
    m_tokenSet = true;
  }

  void disconnectCommands() {
    if (!m_tokenSet || !m_controls) return;
    m_controls.ButtonPressed(m_buttonToken);
    m_controls.PlaybackPositionChangeRequested(m_positionToken);
    m_controls.IsEnabled(false);
    m_tokenSet = false;
  }

  void updateInfo(const SystemMediaControls::Metadata &md,
                  SystemMediaControls::PlaybackStatus status, qint64 positionMs,
                  qint64 durationMs) {
    if (!ensureControls()) return;

    // Подключаем кнопки, как только окно появилось (на старте его могло
    // не быть в platformSetEnabled). Повторные вызовы безопасны.
    connectCommands();

    auto updater = m_controls.Updater();

    updater.MediaProperties().MusicProperties().Title(winrt::to_hstring(md.title.toStdWString()));
    updater.MediaProperties().MusicProperties().Artist(winrt::to_hstring(md.artist.toStdWString()));
    updater.MediaProperties().MusicProperties().AlbumTitle(
        winrt::to_hstring(md.album.toStdWString()));
    updater.MediaProperties().MusicProperties().AlbumArtist(
        winrt::to_hstring(md.artist.toStdWString()));
    updater.MediaProperties().Type(MediaPlaybackType::Music);

    if (durationMs > 0) {
      updater.MediaProperties().Duration(std::chrono::milliseconds(durationMs));
    }

    switch (status) {
    case SystemMediaControls::PlaybackStatus::Playing:
      updater.Status(MediaPlaybackStatus::Playing);
      break;
    case SystemMediaControls::PlaybackStatus::Paused:
      updater.Status(MediaPlaybackStatus::Paused);
      break;
    case SystemMediaControls::PlaybackStatus::Stopped:
      updater.Status(MediaPlaybackStatus::Stopped);
      break;
    }

    updater.Update();
  }

private:
  // Окно приложения — первое видимое top-level окно потока GUI.
  static HWND findAppWindow() {
    HWND window = nullptr;

    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND candidate, LPARAM param) -> BOOL {
          if (GetWindow(candidate, GW_OWNER) == nullptr &&
              IsWindowVisible(candidate)) {
            *reinterpret_cast<HWND *>(param) = candidate;
            return FALSE;
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&window));

    return window;
  }

  SystemMediaTransportControls m_controls = nullptr;
  event_token m_buttonToken;
  event_token m_positionToken;
  bool m_tokenSet = false;
  MediaControlsSMTC *m_owner = nullptr;
};

MediaControlsSMTC::MediaControlsSMTC(QObject *parent)
    : SystemMediaControls(parent), d(new Impl(this)) {}

MediaControlsSMTC::~MediaControlsSMTC() {
  setEnabled(false);
  delete d;
}

void MediaControlsSMTC::platformSetEnabled(bool enabled) {
  if (enabled)
    d->connectCommands();
  else
    d->disconnectCommands();
}

void MediaControlsSMTC::platformSetMetadata(const Metadata &) {
  if (isEnabled()) d->updateInfo(m_metadata, m_status, m_positionMs, m_durationMs);
}

void MediaControlsSMTC::platformSetPlaybackStatus(PlaybackStatus) {
  if (isEnabled()) d->updateInfo(m_metadata, m_status, m_positionMs, m_durationMs);
}

void MediaControlsSMTC::platformSetPosition(qint64) {
  if (isEnabled()) d->updateInfo(m_metadata, m_status, m_positionMs, m_durationMs);
}

void MediaControlsSMTC::platformSetDuration(qint64) {
  if (isEnabled()) d->updateInfo(m_metadata, m_status, m_positionMs, m_durationMs);
}

#endif // YAMUSIC_HAS_CPPWINRT

#endif // Q_OS_WIN