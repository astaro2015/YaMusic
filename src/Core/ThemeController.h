#pragma once

#include <QObject>
#include <QSettings>

// Тёмная тема — сохраняется в QSettings
class ThemeController : public QObject {
  Q_OBJECT

  Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY darkThemeChanged)

  Q_PROPERTY(int miniTheme READ miniTheme WRITE setMiniTheme NOTIFY miniThemeChanged)
  Q_PROPERTY(int miniMeterMode READ miniMeterMode WRITE setMiniMeterMode NOTIFY miniMeterModeChanged)

public:
  explicit ThemeController(QObject *parent = nullptr);

  bool darkTheme() const;
  int miniTheme() const { return m_miniTheme; }
  Q_INVOKABLE void setMiniTheme(int theme);
  int miniMeterMode() const { return m_miniMeterMode; }
  Q_INVOKABLE void setMiniMeterMode(int mode);

  Q_INVOKABLE void setDarkTheme(bool dark);

signals:
  void darkThemeChanged();
  void miniThemeChanged();
  void miniMeterModeChanged();

private:
  bool m_darkTheme = false;
  int m_miniTheme = 0;
  int m_miniMeterMode = 0;
};