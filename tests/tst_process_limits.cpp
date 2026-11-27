#include "../src/Core/ProcessReadLimits.h"
#include <QCoreApplication>
#include <QtTest>
#include <cstdio>
#include <cstring>
class ProcessLimitsTest : public QObject {
  Q_OBJECT
private slots:
  void boundedChildOutput() {
    QProcess process;
    process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--emit-small")});
    QVERIFY(process.waitForFinished(10000));
    QCOMPARE(process.exitCode(), 0);
    process.setReadChannel(QProcess::StandardError);
    QByteArray out("prefix"), err;
    QVERIFY(ProcessReadLimits::append(process,QProcess::StandardOutput,out,64));
    QCOMPARE(out,QByteArray("prefixhello"));
    QCOMPARE(process.readChannel(),QProcess::StandardError);
    QVERIFY(ProcessReadLimits::append(process,QProcess::StandardError,err,5));
    QCOMPARE(err,QByteArray("error"));
    QVERIFY(!ProcessReadLimits::append(process,QProcess::StandardError,err,4));
  }
  void rejectsFloodWithoutCopy() {
    QProcess process;
    process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--emit-large")});
    QVERIFY(process.waitForFinished(10000));
    QCOMPARE(process.exitCode(),0);
    QByteArray out("previous"), err;
    QVERIFY(ProcessReadLimits::available(process,QProcess::StandardOutput)>65536);
    QVERIFY(!ProcessReadLimits::append(process,QProcess::StandardOutput,out,65536));
    QCOMPARE(out,QByteArray("previous"));
    QVERIFY(!ProcessReadLimits::append(process,QProcess::StandardError,err,65536));
    QVERIFY(err.isEmpty());
  }
};
int main(int argc,char **argv) {
  if (argc==2 && std::strcmp(argv[1],"--emit-small")==0) {
    return std::fwrite("hello",1,5,stdout)==5 && std::fwrite("error",1,5,stderr)==5 ? 0 : 1;
  }
  if (argc==2 && std::strcmp(argv[1],"--emit-large")==0) {
    char block[4096]; std::memset(block,'x',sizeof block);
    for (int i=0;i<32;++i) if(std::fwrite(block,1,sizeof block,stdout)!=sizeof block) return 1;
    for (int i=0;i<32;++i) if(std::fwrite(block,1,sizeof block,stderr)!=sizeof block) return 1;
    return 0;
  }
  QCoreApplication app(argc,argv); ProcessLimitsTest test; return QTest::qExec(&test,argc,argv);
}
#include "tst_process_limits.moc"
