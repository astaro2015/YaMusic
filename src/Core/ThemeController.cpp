#include "ThemeController.h"

ThemeController::ThemeController(QObject *parent) : QObject(parent) {
  QSettings settings;
  m_darkTheme = settings.value("theme/dark", false).toBool();
  bool ok=false; const int mini=settings.value("theme/mini", 0).toInt(&ok);
  // Legacy index 4 meant the removed dark dial, not Yamaha.
  const bool legacy = settings.value("theme/miniStyleVersion", 0).toInt() < 1;
  if (ok && mini >= 0 && mini <= (legacy ? 4 : 6))
    m_miniTheme = legacy && mini == 4 ? 3 : mini;
  if (legacy) {
    settings.setValue("theme/mini", m_miniTheme);
    settings.setValue("theme/miniStyleVersion", 1);
  }
  const int mode=settings.value("theme/miniMeterMode",0).toInt(&ok);
  if(ok && mode>=0 && mode<=2) m_miniMeterMode=mode;
}

bool ThemeController::darkTheme() const {
  return m_darkTheme;
}

void ThemeController::setDarkTheme(bool dark) {
  if (m_darkTheme == dark) return;
  m_darkTheme = dark;
  QSettings settings;
  settings.setValue("theme/dark", dark);
  emit darkThemeChanged();
}
void ThemeController::setMiniTheme(int theme) {
  if(theme<0 || theme>6 || theme==m_miniTheme) return;
  m_miniTheme=theme; QSettings().setValue("theme/mini", theme);
  emit miniThemeChanged();
}

void ThemeController::setMiniMeterMode(int mode) {
  if(mode<0 || mode>2 || mode==m_miniMeterMode)return;
  m_miniMeterMode=mode; QSettings().setValue("theme/miniMeterMode",mode);
  emit miniMeterModeChanged();
}
