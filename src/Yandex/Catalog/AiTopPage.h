#pragma once
#include <QByteArray>
#include <QRegularExpression>
#include <QString>
#include <QStringDecoder>
#include <QUrl>

namespace AiTopPage {
inline constexpr qsizetype maxBytes=2*1024*1024;
enum class Redirect { Artist, Home, Rejected };
inline Redirect redirectTarget(const QUrl &url, const QString &id) {
    if (url.scheme() != QStringLiteral("https") ||
        url.host() != QStringLiteral("iimuzyka.top") || url.port(443) != 443 ||
        !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment())
        return Redirect::Rejected;
    if (url.path() == QStringLiteral("/") || url.path().isEmpty()) return Redirect::Home;
    if (url.path() == QLatin1Char('/') + id || url.path() == QLatin1Char('/') + id + QLatin1Char('/'))
        return Redirect::Artist;
    return Redirect::Rejected;
}
// A positive result is a third-party artist-page match, not a track AI verdict.
// This deliberately rejects markup changes, mismatched names and ambiguous pages.
enum class Result { Matched, InvalidInput, InvalidUtf8, MissingTitle, MissingHeading, Ambiguous, UnsupportedMarkup, NameMismatch, TitleMismatch };
inline Result inspect(const QByteArray &body,const QString &artistName) {
    if(body.isEmpty()||body.size()>maxBytes||artistName.trimmed().isEmpty()||artistName.size()>256)return Result::InvalidInput;
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString html=decoder.decode(body);
    if(decoder.hasError())return Result::InvalidUtf8;
    static const QRegularExpression title(QStringLiteral(R"(<title\b[^>]*>([^<>]{1,512})</title\s*>)"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression heading(QStringLiteral(R"(<h1\b[^>]*>([\s\S]{0,4096}?)</h1\s*>)"),QRegularExpression::CaseInsensitiveOption);
    // Only harmless inline presentation tags are accepted. Do not search arbitrary
    // body text or accept another artist appearing in recommendations.
    static const QRegularExpression inlineTag(QStringLiteral(R"(</?(?:span|b|strong|i|em|small)\b(?:\s+[^<>]*)?\s*>)"),QRegularExpression::CaseInsensitiveOption);
    auto normalize=[](QString s){
        s.replace(QStringLiteral("&quot;"),QStringLiteral("\""));
        s.replace(QStringLiteral("&#39;"),QStringLiteral("'"));
        s.replace(QStringLiteral("&apos;"),QStringLiteral("'"));
        s.replace(QStringLiteral("&nbsp;"),QStringLiteral(" "));
        s.replace(QStringLiteral("&lt;"),QStringLiteral("<"));
        s.replace(QStringLiteral("&gt;"),QStringLiteral(">"));
        s.replace(QStringLiteral("&amp;"),QStringLiteral("&"));
        return s.simplified().normalized(QString::NormalizationForm_C).toCaseFolded();
    };
    const auto t=title.match(html), h=heading.match(html);
    if(!t.hasMatch())return Result::MissingTitle;
    if(!h.hasMatch())return Result::MissingHeading;
    if(title.match(html,t.capturedEnd()).hasMatch()||heading.match(html,h.capturedEnd()).hasMatch())return Result::Ambiguous;
    QString headingText=h.captured(1);
    headingText.remove(inlineTag);
    if(headingText.contains(u'<')||headingText.contains(u'>'))return Result::UnsupportedMarkup;
    const QString name=artistName.simplified().normalized(QString::NormalizationForm_C).toCaseFolded();
    if(normalize(headingText)!=name)return Result::NameMismatch;
    if(normalize(t.captured(1))!=name+QStringLiteral(" - ии музыка top"))return Result::TitleMismatch;
    return Result::Matched;
}
inline bool matches(const QByteArray &body,const QString &artistName) {
    return inspect(body,artistName)==Result::Matched;
}
inline QString description(Result result) {
    switch(result) {
    case Result::Matched: return QStringLiteral("карточка исполнителя совпала; внешняя отметка, не подтверждение конкретного трека");
    case Result::InvalidInput: return QStringLiteral("пустой или недопустимый ответ");
    case Result::InvalidUtf8: return QStringLiteral("ответ не UTF-8");
    case Result::MissingTitle: return QStringLiteral("не найден title");
    case Result::MissingHeading: return QStringLiteral("не найден h1");
    case Result::Ambiguous: return QStringLiteral("несколько заголовков title/h1");
    case Result::UnsupportedMarkup: return QStringLiteral("неподдерживаемая разметка h1");
    case Result::NameMismatch: return QStringLiteral("имя в h1 не совпало");
    case Result::TitleMismatch: return QStringLiteral("название страницы не совпало");
    }
    return QStringLiteral("неизвестный результат");
}
}
