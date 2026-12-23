#pragma once
#include "../Models/Track.h"
#include <QJsonArray>
#include <QJsonObject>
#include <utility>

namespace SessionTrack {
inline QJsonObject encode(const Track &track) {
    QJsonArray artists, albums;
    for (const auto &a : track.artists)
        artists.append(QJsonObject{{"id", a.id}, {"name", a.name}, {"cover", a.coverUri}});
    for (const auto &a : track.albums)
        albums.append(QJsonObject{{"id", a.id}, {"title", a.title}, {"cover", a.coverUri},
                                  {"year", a.year}, {"type", a.type}});
    return {{"id", track.id}, {"title", track.title}, {"cover", track.coverUri},
            {"duration", track.durationMs}, {"artists", artists}, {"albums", albums},
            {"available", track.available}, {"localPath", track.localPath},
            {"cuePath", track.localCuePath}, {"cueStart", track.cueStartFrame},
            {"cueEnd", track.cueEndFrame}, {"publicationDate", track.publicationDate.toString(Qt::ISODate)},
            {"normalization", QJsonObject{{"source", int(track.normalization.source)},
                {"level", track.normalization.level}, {"peak", track.normalization.peak}}}};
}
inline bool decode(const QJsonValue &value, Track &out) {
    if (!value.isObject()) return false;
    const auto obj = value.toObject();
    Track track;
    track.id = obj.value("id").toString();
    track.title = obj.value("title").toString();
    track.coverUri = obj.value("cover").toString();
    track.localPath = obj.value("localPath").toString();
    track.localCuePath = obj.value("cuePath").toString();
    if (track.id.isEmpty() || track.id.size() > 256 || track.title.size() > 8192 ||
        track.coverUri.size() > 8192 || track.localPath.size() > 32768 || track.localCuePath.size() > 32768 ||
        isLocalTrackId(track.id) != track.isLocal()) return false;
    track.durationMs = obj.value("duration").toInt(-1);
    track.available = obj.value("available").toBool(true);
    track.cueStartFrame = obj.value("cueStart").toInteger(-1);
    track.cueEndFrame = obj.value("cueEnd").toInteger(-1);
    if (track.durationMs < 0 || track.cueStartFrame < -1 || track.cueEndFrame < -1 ||
        (track.cueStartFrame >= 0 && (!track.isLocal() ||
          (track.cueEndFrame >= 0 && track.cueEndFrame <= track.cueStartFrame)))) return false;
    track.publicationDate = QDateTime::fromString(obj.value("publicationDate").toString(), Qt::ISODate);
    if (!obj.value("artists").isArray() || !obj.value("albums").isArray()) return false;
    const auto artists = obj.value("artists").toArray(), albums = obj.value("albums").toArray();
    if (artists.size() > 256 || albums.size() > 256) return false;
    for (const auto &entry : artists) {
        if (!entry.isObject()) return false;
        const auto a = entry.toObject();
        track.artists.append({a.value("id").toString(), a.value("name").toString(), a.value("cover").toString()});
    }
    for (const auto &entry : albums) {
        if (!entry.isObject()) return false;
        const auto a = entry.toObject();
        track.albums.append({a.value("id").toString(), a.value("title").toString(),
                             a.value("cover").toString(), a.value("year").toInt(), a.value("type").toString()});
    }
    const auto normalization = obj.value("normalization").toObject();
    const auto source = Playback::NormalizationSource(normalization.value("source").toInt());
    if (source == Playback::NormalizationSource::R128)
        track.normalization = Playback::r128Info(normalization.value("level").toDouble(),
                                                normalization.value("peak").toDouble());
    else if (source == Playback::NormalizationSource::Legacy)
        track.normalization = Playback::legacyInfo(normalization.value("level").toDouble(),
                                                  normalization.value("peak").toDouble());
    out = std::move(track);
    return true;
}
}
