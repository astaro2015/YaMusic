#pragma once
#include "AiArtistList.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QSaveFile>
#include <algorithm>

namespace AiTopCache {
inline constexpr qint64 ttlMs=24LL*60*60*1000;
inline constexpr qsizetype maxEntries=1024, maxBytes=2*1024*1024;
struct Entry { QString name; qint64 checkedAt=0; };
using Entries=QHash<QString,Entry>;
inline bool fresh(qint64 checkedAt,qint64 now) {
    return checkedAt>0 && now>=checkedAt && now-checkedAt<ttlMs;
}
// HTTP Retry-After: delay seconds or RFC 2822/HTTP date. A missing or invalid
// value uses 60 seconds. Bound to one day so a broken server cannot stall forever.
inline qint64 retryAfterSeconds(const QByteArray &header,const QDateTime &now){
    bool ok=false;
    auto seconds=header.trimmed().toLongLong(&ok);
    if(!ok){
        auto dateText=QString::fromLatin1(header).trimmed();
        if(dateText.endsWith(QStringLiteral(" GMT"))){dateText.chop(3);dateText+=QStringLiteral("+0000");}
        const auto date=QDateTime::fromString(dateText,Qt::RFC2822Date);
        seconds=date.isValid()?now.secsTo(date):60;
    }
    return std::clamp(seconds, qint64{5}, qint64{86400});
}
inline bool validName(const QString &name) {
    return !name.trimmed().isEmpty() && name.size()<=256 && !name.contains(QChar(u'\0'));
}
// All entries must be structurally valid. Expired/future entries are ignored.
// A malformed file never partially changes the caller's cache.
inline bool decode(const QByteArray &data,qint64 now,Entries &out) {
    if(data.isEmpty()||data.size()>maxBytes)return false;
    QJsonParseError err;
    const auto doc=QJsonDocument::fromJson(data,&err);
    if(err.error!=QJsonParseError::NoError||!doc.isObject())return false;
    const auto root=doc.object();
    if(root.value("schema").toInteger(-1)!=1||!root.value("matches").isArray())return false;
    const auto array=root.value("matches").toArray();
    if(array.size()>maxEntries)return false;
    Entries entries; QSet<QString> seen;
    for(const auto &value:array){
        if(!value.isObject())return false;
        const auto row=value.toObject();
        const auto id=row.value("id").toString(), name=row.value("name").toString();
        const auto stamp=row.value("checkedAt").toInteger(-1);
        if(!AiArtistList::validId(id)||!validName(name)||stamp<=0||seen.contains(id))return false;
        seen.insert(id);
        if(fresh(stamp,now))entries.insert(id,Entry{name,stamp});
    }
    out.swap(entries);return true;
}
inline QByteArray encode(const Entries &entries,qint64 now) {
    if(entries.size()>maxEntries)return {};
    QJsonArray rows;
    for(auto it=entries.cbegin();it!=entries.cend();++it){
        if(!AiArtistList::validId(it.key())||!validName(it->name))return {};
        if(fresh(it->checkedAt,now))rows.append(QJsonObject{{"id",it.key()},{"name",it->name},{"checkedAt",it->checkedAt}});
    }
    const auto data=QJsonDocument(QJsonObject{{"schema",1},{"matches",rows}}).toJson(QJsonDocument::Compact);
    return data.size()<=maxBytes?data:QByteArray{};
}
inline bool load(const QString &path,qint64 now,Entries &out){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>maxBytes)return false;
    return decode(file.read(maxBytes+1),now,out);
}
inline bool save(const QString &path,const Entries &entries,qint64 now){
    const auto data=encode(entries,now);
    if(path.isEmpty()||data.isEmpty()||!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly))return false;
    if(file.write(data)!=data.size()){file.cancelWriting();return false;}
    return file.commit();
}
}
