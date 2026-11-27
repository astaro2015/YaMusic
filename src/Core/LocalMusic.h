#pragma once
#include "../Models/Track.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QStringDecoder>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <utility>

namespace LocalMusic {
inline constexpr int maxTracks = 5000;
inline bool supported(const QString &suffix) {
  const auto ext = suffix.toLower();
  static const QStringList extensions{QStringLiteral("flac"), QStringLiteral("mp3"), QStringLiteral("ape"),
      QStringLiteral("wav"), QStringLiteral("m4a"), QStringLiteral("alac"), QStringLiteral("wv"),
      QStringLiteral("aac"), QStringLiteral("ogg"), QStringLiteral("oga"), QStringLiteral("opus")};
  return extensions.contains(ext);
}
inline bool localUrl(const QUrl &url) {
  return url.isValid() && url.isLocalFile() && !url.hasQuery() && !url.hasFragment() &&
      QDir::isAbsolutePath(url.toLocalFile());
}
inline QUrl normalizedFolder(const QUrl &url) {
  if (!localUrl(url)) return {};
  const QFileInfo info(url.toLocalFile());
  if (!info.isDir() || !info.isReadable()) return {};
  return QUrl::fromLocalFile(QDir::cleanPath(info.absoluteFilePath()));
}
struct Selection { QList<Track> tracks; int index = -1; QString error; };
inline QString localId(const QString &key) {
  return QStringLiteral("local:") + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
}
inline bool sameDirectory(const QFileInfo &file, const QDir &dir) {
#ifdef Q_OS_WIN
  constexpr auto pathCase=Qt::CaseInsensitive;
#else
  constexpr auto pathCase=Qt::CaseSensitive;
#endif
  return QDir::cleanPath(file.absolutePath()).compare(QDir::cleanPath(dir.absolutePath()),pathCase)==0;
}
inline Selection readCue(const QFileInfo &sheet, const QDir &dir) {
  const auto bad=[](){return Selection{{},-1,QStringLiteral("Некорректный или неподдерживаемый CUE: нужны AUDIO, INDEX 01 и локальные файлы той же папки")};};
  QFile f(sheet.absoluteFilePath());
  if(!sameDirectory(sheet,dir)||!sheet.isFile()||sheet.isSymLink()||!sheet.isReadable()||sheet.size()>1024*1024||!f.open(QIODevice::ReadOnly))return bad();
  const auto bytes=f.read(1024*1024+1);if(bytes.size()>1024*1024||f.error()!=QFile::NoError)return bad();
  // UTF-8/UTF-16 with BOM; legacy Windows-1251 fallback for Russian cue sheets.
  auto encoding=QStringConverter::encodingForData(bytes);
  QStringDecoder decoder(encoding.value_or(QStringConverter::Utf8),QStringConverter::Flag::Stateless);
  QString text=decoder(bytes);
  if(decoder.hasError()) {
    if(encoding.has_value())return bad();
    text.clear();text.reserve(bytes.size());
    static constexpr ushort cp1251[]={1026,1027,8218,1107,8222,8230,8224,8225,8364,8240,1033,8249,1034,1036,1035,1039,1106,8216,8217,8220,8221,8226,8211,8212,65533,8482,1113,8250,1114,1116,1115,1119,160,1038,1118,1032,164,1168,166,167,1025,169,1028,171,172,173,174,1031,176,177,1030,1110,1169,181,182,183,1105,8470,1108,187,1112,1029,1109,1111,1040,1041,1042,1043,1044,1045,1046,1047,1048,1049,1050,1051,1052,1053,1054,1055,1056,1057,1058,1059,1060,1061,1062,1063,1064,1065,1066,1067,1068,1069,1070,1071,1072,1073,1074,1075,1076,1077,1078,1079,1080,1081,1082,1083,1084,1085,1086,1087,1088,1089,1090,1091,1092,1093,1094,1095,1096,1097,1098,1099,1100,1101,1102,1103};
    for(unsigned char c:bytes){if(c==0||c==0x98)return bad();text.append(QChar(c<128?ushort(c):cp1251[c-128]));}
  }
  if(text.contains(QChar(0)))return bad();
  if(text.startsWith(QChar(0xfeff)))text.remove(0,1);
  const QRegularExpression fileRe(R"cue(^FILE\s+(?:"([^"]+)"|([^\s]+))\s+(WAVE|MP3|AIFF|BINARY|FLAC|APE|WAVPACK|M4A)$)cue", QRegularExpression::CaseInsensitiveOption);
  const QRegularExpression trackRe(R"(^TRACK\s+(\d{1,2})\s+AUDIO$)", QRegularExpression::CaseInsensitiveOption);
  const QRegularExpression indexRe(R"(^INDEX\s+(\d{2})\s+(\d{1,4}):(\d{2}):(\d{2})$)", QRegularExpression::CaseInsensitiveOption);
  const QRegularExpression metaRe(R"cue(^(TITLE|PERFORMER)\s+(?:"([^"]*)"|(.+))$)cue", QRegularExpression::CaseInsensitiveOption);
  QList<Track> tracks; QSet<QString> seenFiles; QString path, albumArtist; int lastNumber=0, fileTrack=-1;
  for(const auto &raw:text.split(QLatin1Char('\n'))){
    const auto line=raw.trimmed();if(line.isEmpty())continue;
    auto m=fileRe.match(line);
    if(m.hasMatch()){
      if(!path.isEmpty() && (fileTrack<0 || tracks.last().cueStartFrame<0))return bad();
      const auto name=m.captured(1).isEmpty()?m.captured(2):m.captured(1);
      if(name.isEmpty()||name.contains('/')||name.contains('\\')||name.contains(':')||name=="."||name=="..")return bad();
      const QFileInfo target(dir.filePath(name));
      if(!target.isFile()||!target.isReadable()||!supported(target.suffix())||target.isSymLink())return bad();
      auto key=target.canonicalFilePath();
#ifdef Q_OS_WIN
      key=key.toCaseFolded();
#endif
      if(key.isEmpty()||seenFiles.contains(key))return bad();
      seenFiles.insert(key);path=target.absoluteFilePath();fileTrack=-1;continue;
    }
    m=trackRe.match(line);
    if(m.hasMatch()){
      const int number=m.captured(1).toInt();
      if(path.isEmpty()||number<=lastNumber||number>99||(fileTrack>=0&&tracks.last().cueStartFrame<0))return bad();
      lastNumber=number;Track t;t.localPath=path;t.localCuePath=sheet.absoluteFilePath();
      t.id=localId(t.localCuePath+QLatin1Char('\n')+QString::number(number));
      t.title=QStringLiteral("Дорожка %1").arg(number,2,10,QLatin1Char('0'));
      if(!albumArtist.isEmpty())t.artists.append(Artist{{},albumArtist,{}});
      tracks.append(std::move(t));fileTrack=tracks.size()-1;continue;
    }
    m=indexRe.match(line);
    if(m.hasMatch()){
      if(fileTrack<0)return bad();
      const int sec=m.captured(3).toInt(), frame=m.captured(4).toInt(), min=m.captured(2).toInt();
      if(sec>=60||frame>=75||min>=1440)return bad();
      if(m.captured(1)!="01")continue;
      auto &t=tracks.last();const qint64 start=(qint64(min)*60+sec)*75+frame;
      if(t.cueStartFrame>=0)return bad();
      t.cueStartFrame=start;
      if(fileTrack>0 && tracks[fileTrack-1].localPath==path){auto &prev=tracks[fileTrack-1];if(prev.cueStartFrame<0||start<=prev.cueStartFrame)return bad();prev.cueEndFrame=start;prev.durationMs=int((start-prev.cueStartFrame)*1000/75);}
      continue;
    }
    m=metaRe.match(line);
    if(m.hasMatch()){
      const auto value=(m.captured(2).isNull()?m.captured(3):m.captured(2)).left(1024);
      if(m.captured(1).compare("PERFORMER",Qt::CaseInsensitive)==0){if(fileTrack<0)albumArtist=value;else tracks.last().artists={Artist{{},value,{}}};}
      else if(fileTrack>=0&&!value.isEmpty())tracks.last().title=value;
      continue;
    }
    const auto command=line.section(QRegularExpression(QStringLiteral("\\s+")),0,0).toUpper();
    // Do not silently interpret unsupported non-audio tracks or synthetic gaps.
    if(command=="FILE"||command=="TRACK"||command=="INDEX"||command=="PREGAP"||command=="POSTGAP")return bad();
  }
  if(tracks.isEmpty()||fileTrack<0||tracks.last().cueStartFrame<0)return bad();
  for(auto &t:tracks)t.id=localId(t.id+QLatin1Char('\n')+t.localPath+QLatin1Char('\n')+QString::number(t.cueStartFrame)+QLatin1Char('\n')+QString::number(t.cueEndFrame));
  return {tracks,0,{}};
}
// A snapshot of the visible folder, no recursive scanning or server IDs.
inline Selection makeSelection(const QUrl &folder, const QStringList &paths, int selected) {
  Selection result;
  if (!localUrl(folder) || selected < 0 || selected >= paths.size() || paths.size() > maxTracks) return result;
  const QDir dir(folder.toLocalFile());
  if (!dir.exists()) return result;
  const auto parent = QDir::cleanPath(dir.absolutePath());
  const QFileInfo selectedFile(paths.at(selected));
  if(QDir::isAbsolutePath(paths.at(selected)) && selectedFile.suffix().compare(QStringLiteral("cue"),Qt::CaseInsensitive)==0) return readCue(selectedFile,dir);
  for (int i = 0; i < paths.size(); ++i) {
    const auto &path = paths.at(i);
    if (!QDir::isAbsolutePath(path) || path.startsWith(QLatin1String(":/"))) continue;
    const QFileInfo file(path);
#ifdef Q_OS_WIN
    constexpr auto pathCase = Qt::CaseInsensitive;
#else
    constexpr auto pathCase = Qt::CaseSensitive;
#endif
    if (QDir::cleanPath(file.absolutePath()).compare(parent, pathCase) != 0 ||
        !supported(file.suffix()) || !file.isFile() || !file.isReadable()) continue;
    Track track;
    track.localPath = file.absoluteFilePath();
    track.id = localId(track.localPath);
    track.title = file.completeBaseName();
    if (track.title.isEmpty()) track.title = file.fileName();
    if (i == selected) result.index = int(result.tracks.size());
    result.tracks.append(std::move(track));
  }
  if (result.index < 0) return {};
  return result;
}
}
