#pragma once

#include <QString>
#include <QStringList>
#include <QMutex>

// Потокобезопасный журнал и отчёты. В обычном коде доступен подробный
// отчёт; фатальный обработчик использует только заранее открытый файл и
// заранее сформированные данные (без блокировок и сборки стека).
namespace Crash {

// Кольцевой буфер последних сообщений журнала: падение должно унести с
// собой след того, что происходило до него.
class LogRing {
public:
  explicit LogRing(int capacity = 200);

  void append(const QString &line);
  QStringList lines() const;
  int capacity() const;

private:
  const int m_capacity;
  mutable QMutex m_mutex;
  QStringList m_lines;
};

// Шапка отчёта: то, что показывается в списке, не читая отчёт целиком.
struct Header {
  QString reason;      // «SIGSEGV (ошибка сегментации)», «qFatal», «terminate»
  QString timestamp;   // «2026-10-16 14:22:31»
  QString version;     // версия приложения
  QString platform;    // «macOS 15.3 (arm64)»
  QString environment; // Qt, номер процесса, каталог запуска
};

// Шапка для отчёта, который пишется сейчас: время берётся текущее, версия —
// из install().
Header makeHeader(const QString &reason);

// Разбор шапки из текста отчёта. Незаполненные поля остаются пустыми.
Header parseHeader(const QString &text);

// Текст отчёта: шапка, хвост журнала и стек вызовов.
QString composeReport(const Header &header, const QStringList &logTail,
                      const QString &backtrace);

// Каталог отчётов (~/Library/Application Support/YaMusic/crashes и
// аналогичные на других системах).
QString reportsDir();

// Файлы отчётов, новые первыми.
QStringList reportPaths();

QString readReport(const QString &path);
Header readReportHeader(const QString &path);

// Перехват падений: сигналы, terminate и журнал Qt. Ставится один раз при
// запуске, после создания приложения (нужен путь к каталогу данных).
void install(const QString &version);

// Запись подробного отчёта только из обычного кода.
// Возвращает путь файла или пустую строку, если записать не удалось.
QString writeReport(const QString &reason, const QString &backtrace = {});

} // namespace Crash
