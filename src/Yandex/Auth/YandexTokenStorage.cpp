#include "YandexTokenStorage.h"
#include <QSettings>

namespace {
constexpr const char *OrganizationName = "my.appyamusic";
constexpr const char *ApplicationName = "appYaMusic";
constexpr const char *TokenKey = "yandex/token";
// NativeFormat stays exactly as in the original app. Only the two isolated
// CTest executables compile this translation unit with the test definition.
#ifdef YAMUSIC_TEST_TOKEN_STORAGE
constexpr auto StorageFormat = QSettings::IniFormat;
#else
constexpr auto StorageFormat = QSettings::NativeFormat;
#endif
} // namespace

QString YandexTokenStorage::load() {
  QSettings settings(StorageFormat, QSettings::UserScope, OrganizationName, ApplicationName);
  return settings.value(TokenKey).toString();
}

bool YandexTokenStorage::saveToken(const QString &token) {
  if (token.isEmpty()) {
    return false;
  }

  QSettings settings(StorageFormat, QSettings::UserScope, OrganizationName, ApplicationName);
  settings.setValue(TokenKey, token);
  settings.sync();
  return settings.status() == QSettings::NoError;
}

bool YandexTokenStorage::clearToken() {
  QSettings settings(StorageFormat, QSettings::UserScope, OrganizationName, ApplicationName);
  settings.remove(TokenKey);
  settings.sync();
  return settings.status() == QSettings::NoError;
}