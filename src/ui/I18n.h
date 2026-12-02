#pragma once

#include <QString>

// Lightweight application language setting.  Only the intro screen is
// localized for now; the language is persisted and can be switched at
// runtime from the context menu or with --lang en|zh.
namespace I18n {

enum class Language { SimplifiedChinese, English };

Language language();
void setLanguage(Language language);

QString languageCode(Language language);
QString languageName(Language language);

QString introTitle();
QString introTagline();
QString introSkip();
QString introTitleFontFamily();
qreal introTitleTracking();

} // namespace I18n
