#include "../src/Core/LocalMusic.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <cassert>

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir tmp, other;
  assert(tmp.isValid() && other.isValid());
  assert(isLocalTrackId(" local:opaque ") && isLocalTrackId("LOCAL:opaque"));
  assert(!isLocalTrackId("123:456") && !isLocalTrackId("123"));
  const auto create = [](const QString &path) {
    QFile f(path); assert(f.open(QIODevice::WriteOnly)); assert(f.write("test",4)==4);
  };
  const auto one = tmp.filePath(QString::fromUtf8("01 Трек #100%.FLAC"));
  const auto two = tmp.filePath("02 song.mp3");
  const auto wrong = tmp.filePath("03 note.txt");
  const auto outside = other.filePath("outside.flac");
  create(one); create(two); create(wrong); create(outside);
  assert(QDir(tmp.path()).mkdir("folder.flac"));
  const QUrl folder = QUrl::fromLocalFile(tmp.path());
  const QStringList paths{wrong, one, outside, tmp.filePath("folder.flac"), two, tmp.filePath("missing.mp3")};
  auto selection = LocalMusic::makeSelection(folder, paths, 4);
  assert(selection.index==1 && selection.tracks.size()==2);
  assert(selection.tracks.at(0).isLocal() && selection.tracks.at(1).isLocal());
  assert(selection.tracks.at(0).title==QString::fromUtf8("01 Трек #100%"));
  assert(selection.tracks.at(1).localPath==two);
  assert(selection.tracks.at(0).id.startsWith("local:") && !selection.tracks.at(0).id.contains(tmp.path()));
  assert(selection.tracks.at(0).id != selection.tracks.at(1).id);
  assert(LocalMusic::makeSelection(folder,paths,0).tracks.isEmpty());
  assert(LocalMusic::makeSelection(folder,paths,2).tracks.isEmpty());
  assert(LocalMusic::makeSelection(folder,paths,3).tracks.isEmpty());
  assert(LocalMusic::makeSelection(folder,paths,5).tracks.isEmpty());
  assert(LocalMusic::makeSelection(folder,paths,-1).tracks.isEmpty());
  assert(LocalMusic::makeSelection(QUrl("https://example.com"),paths,1).tracks.isEmpty());
  QStringList excessive; for(int i=0;i<LocalMusic::maxTracks+1;++i) excessive.append(one);
  assert(LocalMusic::makeSelection(folder,excessive,0).tracks.isEmpty());
  assert(QFile::remove(one));
  assert(LocalMusic::makeSelection(folder,paths,1).tracks.isEmpty());
  return 0;
}
