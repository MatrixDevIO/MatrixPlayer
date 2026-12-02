#include "ui/I18n.h"

#include <QSettings>

namespace {

const QLatin1String kSettingKey("ui/language");

I18n::Language loadLanguage()
{
    QSettings settings;
    const QString code = settings.value(kSettingKey, QStringLiteral("zh_CN")).toString();
    return code == QStringLiteral("en") ? I18n::Language::English
                                       : I18n::Language::SimplifiedChinese;
}

I18n::Language& currentLanguage()
{
    static I18n::Language language = loadLanguage();
    return language;
}

} // namespace

namespace I18n {

Language language()
{
    return currentLanguage();
}

void setLanguage(Language language)
{
    currentLanguage() = language;
    QSettings settings;
    settings.setValue(kSettingKey, languageCode(language));
}

QString languageCode(Language language)
{
    return language == Language::English ? QStringLiteral("en") : QStringLiteral("zh_CN");
}

QString languageName(Language language)
{
    return language == Language::English ? QStringLiteral("English")
                                         : QStringLiteral("简体中文");
}

QString introTitle()
{
    return language() == Language::English ? QStringLiteral("MATRIX PLAYER")
                                           : QStringLiteral("矩阵播放器");
}

QString introTagline()
{
    return language() == Language::English
               ? QStringLiteral("IMMERSIVE  ·  LOCAL  ·  PLAYBACK")
               : QStringLiteral("沉浸  ·  本地  ·  纯粹播放");
}

QString introSkip()
{
    return language() == Language::English ? QStringLiteral("SKIP") : QStringLiteral("跳过");
}

QString introTitleFontFamily()
{
    return language() == Language::English ? QStringLiteral("Segoe UI")
                                           : QStringLiteral("Microsoft YaHei UI");
}

qreal introTitleTracking()
{
    return language() == Language::English ? 5.5 : 12.0;
}

} // namespace I18n
