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
  assert(LocalMusic::normalizedFolder(folder) == folder);
  assert(LocalMusic::normalizedFolder(QUrl::fromLocalFile(tmp.filePath("folder.flac/.."))) == folder);
  assert(LocalMusic::normalizedFolder(QUrl::fromLocalFile(one)).isEmpty());
  assert(LocalMusic::normalizedFolder(QUrl::fromLocalFile(tmp.filePath("missing"))).isEmpty());
  assert(LocalMusic::normalizedFolder(QUrl("https://example.com")).isEmpty());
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
  // Every new extension is accepted case-insensitively; CUE is not an audio file.
  for(const QString ext:{"APE","WAV","M4A","ALAC","WV","AAC","OGG","OGA","OPUS"}) {
    const auto path=tmp.filePath("source."+ext);create(path);
    assert(LocalMusic::supported(ext));
    const auto row=LocalMusic::makeSelection(folder,{path},0);
    assert(row.index==0 && row.tracks.size()==1 && row.tracks.first().isLocal());
  }
  assert(!LocalMusic::supported("cue"));
  const auto ape=tmp.filePath("source.APE");
  const auto sheet=tmp.filePath("album.cue");
  const auto writeCue=[&](const QByteArray &text){QFile f(sheet);assert(f.open(QIODevice::WriteOnly|QIODevice::Truncate));assert(f.write(text)==text.size());};
  writeCue("PERFORMER \"Album artist\"\nFILE \"source.APE\" WAVE\n  TRACK 01 AUDIO\n    TITLE \"First\"\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    TITLE \"Second\"\n    INDEX 00 01:00:00\n    INDEX 01 01:02:37\nFILE \"source.WAV\" WAVE\n  TRACK 03 AUDIO\n    INDEX 01 00:00:00\n");
  const auto cue=LocalMusic::makeSelection(folder,{ape,sheet},1);
  assert(cue.index==0 && cue.tracks.size()==3);
  assert(cue.tracks[0].title=="First" && cue.tracks[0].artists[0].name=="Album artist");
  assert(cue.tracks[0].cueStartFrame==0 && cue.tracks[0].cueEndFrame==4687);
  assert(cue.tracks[0].durationMs==62493 && cue.tracks[1].cueEndFrame==-1);
  assert(cue.tracks[1].localCuePath==sheet && cue.tracks[1].localPath==ape);
  assert(cue.tracks[0].id!=cue.tracks[1].id && isLocalTrackId(cue.tracks[0].id));
  assert(LocalMusic::makeSelection(folder,{ape,sheet},0).tracks.size()==1);
  writeCue("FILE \"source.APE\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 01 00:00:00\n");
  assert(LocalMusic::makeSelection(folder,{sheet},0).index==-1);
  writeCue("FILE \"../outside.flac\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n");
  assert(LocalMusic::makeSelection(folder,{sheet},0).index==-1);
  writeCue("FILE \"source.APE\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:75\n");
  assert(LocalMusic::makeSelection(folder,{sheet},0).index==-1);
  writeCue("FILE \"source.APE\" WAVE\nTRACK 01 AUDIO\nPREGAP 00:02:00\nINDEX 01 00:00:00\n");
  assert(LocalMusic::makeSelection(folder,{sheet},0).index==-1);
  writeCue(QByteArray("FILE \"source.APE\" WAVE\nTRACK 01 AUDIO\nTITLE \"")+QByteArray::fromHex("d2f0e5ea")+"\"\nINDEX 01 00:00:00\n");
  const auto legacy=LocalMusic::makeSelection(folder,{sheet},0);
  assert(legacy.index==0 && legacy.tracks.first().title==QString::fromUtf8("Трек"));
  assert(QFile::remove(one));
  assert(LocalMusic::makeSelection(folder,paths,1).tracks.isEmpty());
  return 0;
}
