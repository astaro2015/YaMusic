#include "AuthController.h"
#include "../Yandex/Account/AccountService.h"
#include "../Yandex/Auth/YandexAuth.h"

AuthController::AuthController(YandexAuth *auth, AccountService *accountService, QObject *parent)
    : QObject(parent), m_auth(auth), m_accountService(accountService) {
  Q_ASSERT(m_auth != nullptr);
  Q_ASSERT(m_accountService != nullptr);

  m_retry.setSingleShot(true);
  connect(&m_retry, &QTimer::timeout, this, &AuthController::retryAccount);
  connect(m_accountService, &AccountService::accountReceived, this, [this](const Account &account) {
    if (!m_auth->isAuthenticated() || !checking()) return;
    m_retry.stop();
    m_retrySeconds = 5;
    m_account = account;
    emit accountChanged();
    setState(State::Authenticated);
  });
  connect(m_accountService, &AccountService::accountCheckFailed, this,
          [this](const QString &message, bool unauthorized) {
    if (!checking()) return;
    if (unauthorized) {
      m_retry.stop();
      setState(State::SignedOut, message);
      emit errorOccurred(message);
      return;
    }
    const int delay = m_retrySeconds;
    m_retrySeconds = qMin(60, delay * 2);
    m_retry.start(delay * 1000);
    setState(State::Waiting, message + QStringLiteral(" Сохранённый вход не удалён. Повтор через %1 с.").arg(delay));
  });
  // Wait until main has connected both controllers before starting one request.
  if (m_auth->isAuthenticated()) setState(State::Waiting, QStringLiteral("Восстановление сохранённого входа…"));
}

bool AuthController::authenticated() const { return m_state == State::Authenticated; }
bool AuthController::restoring() const { return m_state == State::Checking || m_state == State::Waiting; }
bool AuthController::checking() const { return m_state == State::Checking; }
QString AuthController::statusMessage() const { return m_statusMessage; }

void AuthController::setState(State state, const QString &message) {
  const bool wasAuthenticated = authenticated();
  m_state = state;
  m_statusMessage = message;
  emit stateChanged();
  if (wasAuthenticated != authenticated()) emit authenticatedChanged();
}

void AuthController::retryAccount() {
  if (!restoring() || checking() || !m_auth->isAuthenticated()) return;
  loadAccount();
}

QString AuthController::displayName() const {
  return m_account.displayName;
}

QString AuthController::login() const {
  return m_account.login;
}

QString AuthController::extractToken(const QString &input) const {
  const QString value = input.trimmed();
  const QString marker = "access_token=";
  const int start = value.indexOf(marker);

  // Обычный токен — оставляем как есть.
  if (start < 0) return value;
  const int tokenStart = start + marker.length();
  const int tokenEnd = value.indexOf('&', tokenStart);
  if (tokenEnd < 0) return value.mid(tokenStart).trimmed();
  return value.mid(tokenStart, tokenEnd - tokenStart).trimmed();
}

void AuthController::loginWithToken(const QString &token) {
  const QString extractedToken = extractToken(token);

  if (extractedToken.isEmpty()) {
    emit errorOccurred("Не удалось найти OAuth-токен");
    return;
  }

  if (!m_auth->setToken(extractedToken)) {
    emit errorOccurred("Не удалось сохранить токен");
    return;
  }

  m_retrySeconds = 5;
  m_account = Account{};
  emit accountChanged();
  loadAccount();
}

void AuthController::logout() {
  if (!m_auth->clearToken()) {
    m_statusMessage = QStringLiteral("Не удалось удалить токен.");
    emit stateChanged();
    emit errorOccurred(m_statusMessage);
    return;
  }

  m_retry.stop();
  m_retrySeconds = 5;
  m_account = Account{};
  emit accountChanged();
  setState(State::SignedOut);
}

void AuthController::loadAccount() {
  m_retry.stop();
  setState(State::Checking, QStringLiteral("Проверка сохранённого входа…"));
  m_accountService->loadAccount();
}
