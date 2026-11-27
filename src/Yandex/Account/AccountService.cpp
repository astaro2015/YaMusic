#include "AccountService.h"
#include "../../Yandex/Auth/YandexAuth.h"
#include "../../Yandex/YandexClient.h"

AccountService::AccountService(YandexAuth *auth, QObject *parent, YandexClient *client)
    : QObject(parent), m_auth(auth), m_yandexClient(client ? client : new YandexClient(this)) {
  Q_ASSERT(m_auth);
  connect(m_auth, &YandexAuth::authenticationChanged, this, [this]() {
    m_pending = false;
    m_yandexClient->cancelAccountStatus();
  });
  connect(m_yandexClient, &YandexClient::accountReceived, this,
          [this](const Account &account) {
    if (!m_pending) return;
    m_pending = false;
    emit accountReceived(account);
  });
  connect(m_yandexClient, &YandexClient::accountRequestFailed, this,
          [this](const QString &message, bool unauthorized) {
    if (!m_pending) return;
    m_pending = false;
    emit accountCheckFailed(message, unauthorized);
    emit errorOccurred(message);
  });
}

void AccountService::loadAccount() {
  if (m_pending || !m_auth->isAuthenticated()) return;
  m_pending = true;
  m_yandexClient->setToken(m_auth->token());
  m_yandexClient->getAccountStatus();
}
