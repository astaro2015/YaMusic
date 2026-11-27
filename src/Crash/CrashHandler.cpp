#include "CrashHandler.h"
#include "EmergencyWrite.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSysInfo>
#include <QtGlobal>
#include <QMutexLocker>
#include <QUuid>
#include <atomic>
#include <array>
#include <algorithm>

#include <csignal>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Crash {

LogRing::LogRing(int capacity) : m_capacity(qMax(1, capacity)) {}

void LogRing::append(const QString &line) {
  QMutexLocker lock(&m_mutex);
  m_lines.append(line.left(4096));

  while (m_lines.size() > m_capacity)
    m_lines.removeFirst();
}

QStringList LogRing::lines() const {
  QMutexLocker lock(&m_mutex);
  return m_lines;
}

int LogRing::capacity() const {
  return m_capacity;
}

namespace {

// Версия, имя и каталоги: нужны обработчикам сигналов, поэтому хранятся
// статически, а не спрашиваются у приложения в момент падения.
QString g_version = QStringLiteral("0.0.0");
QByteArray g_reportsDir;
// Intentionally process-lifetime: Qt can log during static teardown.
LogRing &logRing() { static auto *ring = new LogRing(200); return *ring; }
std::atomic<QtMessageHandler> g_previousHandler{nullptr};
bool g_installed = false;

QString formatLogLine(QtMsgType type, const QMessageLogContext &context, const QString &message) {
  const char *level = "debug";

  switch (type) {
  case QtDebugMsg:
    level = "debug";
    break;
  case QtInfoMsg:
    level = "info";
    break;
  case QtWarningMsg:
    level = "warning";
    break;
  case QtCriticalMsg:
    level = "critical";
    break;
  case QtFatalMsg:
    level = "fatal";
    break;
  }

  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
  const QString where = context.category != nullptr && qstrlen(context.category) > 0
                            ? QString::fromLatin1(context.category)
                            : QString();

  return QStringLiteral("[%1] %2 %3%4")
      .arg(stamp, QString::fromLatin1(level), where.isEmpty() ? QString() : where + QStringLiteral(": "),
           message);
}

QString crashReportsDir() {
  const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

  return (base.isEmpty() ? QDir::homePath() + QStringLiteral("/.yamusic") : base) +
         QStringLiteral("/crashes");
}

QString reportFileName() {
  // Миллисекунды в имени — чтобы два отчёта из одной секунды (qFatal и
  // следом сигнал) не затёрли друг друга.
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));

  return QStringLiteral("crash-%1-%2-%3.log").arg(stamp).arg(QCoreApplication::applicationPid()).arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
}

QString backtraceText() {
#ifdef Q_OS_WIN
  void *frames[64] = {};
  const USHORT count = CaptureStackBackTrace(0, 64, frames, nullptr);

  QStringList lines;

  for (USHORT i = 0; i < count; ++i)
    lines.append(QStringLiteral("%1  %2").arg(i, 3).arg(QString::number(reinterpret_cast<quintptr>(frames[i]), 16)));

  // Символы на Windows требуют DbgHelp и доступа к pdb — адресов достаточно.
  return lines.join(QLatin1Char('\n'));
#else
  void *frames[64] = {};
  const int count = ::backtrace(frames, 64);

  if (count <= 0)
    return {};

  char **symbols = ::backtrace_symbols(frames, count);

  if (symbols == nullptr)
    return {};

  QStringList lines;

  for (int i = 0; i < count; ++i)
    lines.append(QString::fromLatin1(symbols[i]));

  free(symbols);
  return lines.join(QLatin1Char('\n'));
#endif
}

// The fatal path uses only prebuilt bytes, a pre-opened OS file and a
// lock-free reentrancy guard. No Qt, allocation, stack unwinding or log locks.
enum class Emergency : size_t { segv, abrt, bus, ill, fpe, terminate, fatal, other, count };
struct EmergencyRecord { std::array<char,4096> bytes{}; size_t length=0; };
std::array<EmergencyRecord,static_cast<size_t>(Emergency::count)> g_emergency{};
std::atomic_flag g_emergencyWritten=ATOMIC_FLAG_INIT;
QString g_emergencyPath;
#ifdef Q_OS_WIN
HANDLE g_emergencyFile=INVALID_HANDLE_VALUE;
#else
int g_emergencyFile=-1;
#endif
void emergencyWrite(Emergency kind) noexcept {
  if(g_emergencyWritten.test_and_set(std::memory_order_relaxed))return;
  const auto &r=g_emergency[static_cast<size_t>(kind)];
#ifdef Q_OS_WIN
  if(g_emergencyFile!=INVALID_HANDLE_VALUE){
    if (writeEmergencyBytes(r.bytes.data(), r.length, [](const char *bytes, size_t remaining) noexcept {
      DWORD written = 0;
      const bool ok = ::WriteFile(g_emergencyFile, bytes, static_cast<DWORD>(remaining), &written, nullptr);
      return EmergencyWriteResult{ok ? static_cast<size_t>(written) : 0, false};
    })) return;
  }
  constexpr char fallback[]="YaMusic: emergency crash report unavailable or incomplete\n";
  DWORD ignored=0; const HANDLE err=::GetStdHandle(STD_ERROR_HANDLE);
  if(err && err!=INVALID_HANDLE_VALUE) ::WriteFile(err,fallback,sizeof(fallback)-1,&ignored,nullptr);
#else
  if(g_emergencyFile>=0){
    if (writeEmergencyBytes(r.bytes.data(), r.length, [](const char *bytes, size_t remaining) noexcept {
      const auto written = ::write(g_emergencyFile, bytes, remaining);
      return EmergencyWriteResult{written > 0 ? static_cast<size_t>(written) : 0,
                                  written < 0 && errno == EINTR};
    })) return;
  }
  constexpr char fallback[]="YaMusic: emergency crash report unavailable or incomplete\n";
  const auto ignored=::write(STDERR_FILENO,fallback,sizeof(fallback)-1);(void)ignored;
#endif
}
void cleanupEmergency() {
  // Claim the record before closing the handle, so a late signal cannot write
  // to a descriptor that has already been closed/reused.
  if(g_emergencyWritten.test_and_set(std::memory_order_relaxed))return;
#ifdef Q_OS_WIN
  if(g_emergencyFile!=INVALID_HANDLE_VALUE)::CloseHandle(g_emergencyFile);
#else
  if(g_emergencyFile>=0)::close(g_emergencyFile);
#endif
  QFile::remove(g_emergencyPath);
}
void prepareEmergency() {
  const std::array<QString,static_cast<size_t>(Emergency::count)> reasons={
    QStringLiteral("SIGSEGV (ошибка сегментации)"),QStringLiteral("SIGABRT (аварийное завершение)"),
    QStringLiteral("SIGBUS (ошибка доступа к памяти)"),QStringLiteral("SIGILL (недопустимая инструкция)"),
    QStringLiteral("SIGFPE (ошибка вычислений)"),QStringLiteral("terminate (необработанное исключение)"),
    QStringLiteral("qFatal"),QStringLiteral("необработанное исключение")};
  for(size_t i=0;i<reasons.size();++i){
    auto header=makeHeader(reasons[i]);
    // These are startup metadata, not the exact crash time.
    header.timestamp=QStringLiteral("неизвестно (подготовлен при запуске %1)").arg(header.timestamp);
    const auto text=composeReport(header,{QStringLiteral("Аварийный минимальный отчёт: журнал и стек не снимаются в повреждённом процессе.")},{}).toUtf8();
    auto &r=g_emergency[i];r.length=(std::min)(r.bytes.size(),size_t(text.size()));
    std::memcpy(r.bytes.data(),text.constData(),r.length);
  }
  g_emergencyPath=QDir(QString::fromUtf8(g_reportsDir)).filePath(reportFileName());
#ifdef Q_OS_WIN
  g_emergencyFile=::CreateFileW(reinterpret_cast<LPCWSTR>(g_emergencyPath.utf16()),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
#else
  const auto path=QFile::encodeName(g_emergencyPath);
  g_emergencyFile=::open(path.constData(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
#endif
#ifdef Q_OS_WIN
  const bool opened=g_emergencyFile!=INVALID_HANDLE_VALUE;
#else
  const bool opened=g_emergencyFile>=0;
#endif
  if(!opened){
    std::fputs("YaMusic: cannot create emergency crash report at startup\n",stderr);
    std::fflush(stderr);
    g_emergencyPath.clear(); // never remove an existing file after failed exclusive open
    return;
  }
  std::atexit(cleanupEmergency);
}

// Detailed report from normal code only. Never called by fatal handlers.
QString persistReport(const QString &reason, const QString &stack) {
  const QString text =
      composeReport(makeHeader(reason), logRing().lines(),
                    stack.isEmpty() ? backtraceText() : stack);

  const QDir dir(g_reportsDir.isEmpty() ? crashReportsDir() : QString::fromUtf8(g_reportsDir));

  if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
    return {};

  const QString path = dir.filePath(reportFileName());
  QFile file(path);

  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return {};

  const auto bytes=text.toUtf8();
  if(file.write(bytes)!=bytes.size()||!file.flush()){file.close();QFile::remove(path);return {};}
  file.close();
  return path;
}

void writeToStderr(QtMsgType type, const QMessageLogContext &context, const QString &message) {
  const QByteArray line = qFormatLogMessage(type, context, message).toLocal8Bit();

  std::fputs(line.constData(), stderr);
  std::fputc('\n', stderr);
  std::fflush(stderr);
}

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message) {
  // Fatal messages may occur while the heap or the normal log lock is compromised.
  if(type==QtFatalMsg){emergencyWrite(Emergency::fatal);return;}
  logRing().append(formatLogLine(type, context, message.left(4096)));

  if (const auto previous=g_previousHandler.load(std::memory_order_acquire)) {
    previous(type, context, message);
    return;
  }

  // Прежнего обработчика не было: Qt печатал сообщения сам. Повторяем это,
  // иначе вывод в консоль пропал бы вместе с отчётами.
  writeToStderr(type, context, message);
}

void signalHandler(int signal) {
  switch(signal){
  case SIGSEGV: emergencyWrite(Emergency::segv);break;
  case SIGABRT: emergencyWrite(Emergency::abrt);break;
#ifndef Q_OS_WIN
  case SIGBUS: emergencyWrite(Emergency::bus);break;
#endif
  case SIGILL: emergencyWrite(Emergency::ill);break;
  case SIGFPE: emergencyWrite(Emergency::fpe);break;
  default: emergencyWrite(Emergency::other);break;
  }
  ::signal(signal,SIG_DFL);
  ::raise(signal);
}
void terminateHandler() {
  emergencyWrite(Emergency::terminate);
  std::_Exit(EXIT_FAILURE);
}

} // namespace

Header makeHeader(const QString &reason) {
  Header header;

  header.reason = reason;
  header.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
  header.version = g_version;
  header.platform = QStringLiteral("%1 (%2)")
                        .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
  header.environment = QStringLiteral("Qt %1 · процесс %2 · каталог %3")
                           .arg(QString::fromLatin1(qVersion()))
                           .arg(QCoreApplication::applicationPid())
                           .arg(QDir::currentPath());

  return header;
}

Header parseHeader(const QString &text) {
  Header header;

  const QStringList lines = text.split(QLatin1Char('\n'));

  // Разбираем только шапку: дальше идут журнал и стек, и строка оттуда с
  // тем же началом не должна попасть в поле.
  for (const QString &line : lines) {
    const QString trimmed = line.trimmed();

    if (trimmed.startsWith(QStringLiteral("---")))
      break;

    auto valueOf = [&trimmed](const QString &prefix) {
      return trimmed.startsWith(prefix) ? trimmed.mid(prefix.size()).trimmed() : QString();
    };

    if (const QString reason = valueOf(QStringLiteral("Причина:")); !reason.isEmpty())
      header.reason = reason;
    else if (const QString stamp = valueOf(QStringLiteral("Время:")); !stamp.isEmpty())
      header.timestamp = stamp;
    else if (const QString version = valueOf(QStringLiteral("Версия:")); !version.isEmpty())
      header.version = version;
    else if (const QString platform = valueOf(QStringLiteral("Платформа:")); !platform.isEmpty())
      header.platform = platform;
    else if (const QString environment = valueOf(QStringLiteral("Окружение:"));
             !environment.isEmpty())
      header.environment = environment;
  }

  return header;
}

QString composeReport(const Header &header, const QStringList &logTail, const QString &backtrace) {
  QStringList lines;

  lines.append(QStringLiteral("Отчёт о падении YaMusic"));
  lines.append(QString());
  lines.append(QStringLiteral("Причина: %1").arg(header.reason));
  lines.append(QStringLiteral("Время: %1").arg(header.timestamp));
  lines.append(QStringLiteral("Версия: %1").arg(header.version));
  lines.append(QStringLiteral("Платформа: %1").arg(header.platform));

  if (!header.environment.isEmpty())
    lines.append(QStringLiteral("Окружение: %1").arg(header.environment));

  lines.append(QString());
  lines.append(QStringLiteral("--- Последние сообщения журнала ---"));

  if (logTail.isEmpty())
    lines.append(QStringLiteral("(журнал пуст)"));
  else
    lines.append(logTail.join(QLatin1Char('\n')));

  lines.append(QString());
  lines.append(QStringLiteral("--- Стек вызовов ---"));
  lines.append(backtrace.isEmpty() ? QStringLiteral("(стек недоступен)") : backtrace);
  lines.append(QString());

  return lines.join(QLatin1Char('\n'));
}

QString reportsDir() {
  return crashReportsDir();
}

QStringList reportPaths() {
  const QDir dir(reportsDir());

  if (!dir.exists())
    return {};

  const QStringList names =
      dir.entryList({QStringLiteral("crash-*.log")}, QDir::Files, QDir::Time);

  QStringList paths;

  for (const QString &name : names) {
    const auto path=dir.filePath(name);
    if(QFileInfo(path).size()>0)paths.append(path);
  }

  return paths;
}

QString readReport(const QString &path) {
  QFile file(path);

  if (!file.open(QIODevice::ReadOnly))
    return {};

  constexpr qint64 limit = 4LL * 1024 * 1024;
  const auto data = file.read(limit + 1);
  if (file.error() != QFileDevice::NoError) return {};
  auto text = QString::fromUtf8(data.left(limit));
  if (data.size() > limit || !file.atEnd())
    text += QStringLiteral("\n[Отчёт усечён: предел 4 МиБ. Полный файл сохранён на диске.]\n");
  return text;
}

Header readReportHeader(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  const auto data = file.read(16 * 1024);
  if (file.error() != QFileDevice::NoError) return {};
  return parseHeader(QString::fromUtf8(data));
}

void install(const QString &version) {
  if (g_installed)
    return;

  g_installed = true;
  g_version = version.isEmpty() ? QStringLiteral("0.0.0") : version;
  g_reportsDir = crashReportsDir().toUtf8();

  QDir().mkpath(QString::fromUtf8(g_reportsDir));

  prepareEmergency();
  (void)logRing();
  g_previousHandler.store(qInstallMessageHandler(messageHandler),std::memory_order_release);
  std::set_terminate(terminateHandler);

#ifdef Q_OS_WIN
  // На Windows сигналы POSIX-модели не ловят нарушение доступа: падение
  // приходит необработанным исключением; пишем только минимальный отчёт.
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS *exception) -> LONG {
    emergencyWrite((exception && exception->ExceptionRecord && exception->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) ? Emergency::segv : Emergency::other);

    return EXCEPTION_EXECUTE_HANDLER;
  });
#endif
  for (int signal : {SIGSEGV, SIGABRT, SIGILL, SIGFPE})
    ::signal(signal, signalHandler);
#ifndef Q_OS_WIN
  ::signal(SIGBUS, signalHandler);
#endif
}

QString writeReport(const QString &reason, const QString &backtrace) {
  return persistReport(reason, backtrace);
}

} // namespace Crash
