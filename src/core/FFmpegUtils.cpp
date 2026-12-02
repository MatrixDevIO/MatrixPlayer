#include "core/FFmpegUtils.h"

#include <QHash>
#include <QStringList>

#include <cmath>

extern "C" {
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
}

namespace FFmpegUtils {

void init()
{
    av_log_set_level(AV_LOG_WARNING);
}

std::string errorString(int errorCode)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errorCode, buffer, sizeof(buffer));
    return std::string(buffer);
}

QString formatTime(qint64 milliseconds)
{
    if (milliseconds < 0)
        return QStringLiteral("--:--");

    const qint64 totalSeconds = milliseconds / 1000;
    const qint64 hours = totalSeconds / 3600;
    const qint64 minutes = (totalSeconds % 3600) / 60;
    const qint64 seconds = totalSeconds % 60;

    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

QString formatTimePrecise(double seconds)
{
    if (seconds < 0.0 || !std::isfinite(seconds))
        return QStringLiteral("--:--.--");
    const qint64 ms = static_cast<qint64>(seconds * 1000.0);
    return formatTime(ms) + QStringLiteral(".") +
           QStringLiteral("%1").arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

QString streamLanguage(AVStream* stream)
{
    if (!stream)
        return QString();
    const AVDictionaryEntry* entry = av_dict_get(stream->metadata, "language", nullptr, 0);
    if (!entry || !entry->value)
        return QString();

    const QString code = QString::fromLatin1(entry->value).toLower();
    static const QHash<QString, QString> names = {
        {QStringLiteral("chi"), QStringLiteral("中文")},
        {QStringLiteral("zho"), QStringLiteral("中文")},
        {QStringLiteral("zh"), QStringLiteral("中文")},
        {QStringLiteral("eng"), QStringLiteral("英语")},
        {QStringLiteral("en"), QStringLiteral("英语")},
        {QStringLiteral("jpn"), QStringLiteral("日语")},
        {QStringLiteral("ja"), QStringLiteral("日语")},
        {QStringLiteral("kor"), QStringLiteral("韩语")},
        {QStringLiteral("ko"), QStringLiteral("韩语")},
        {QStringLiteral("fre"), QStringLiteral("法语")},
        {QStringLiteral("fra"), QStringLiteral("法语")},
        {QStringLiteral("ger"), QStringLiteral("德语")},
        {QStringLiteral("deu"), QStringLiteral("德语")},
        {QStringLiteral("spa"), QStringLiteral("西班牙语")},
        {QStringLiteral("rus"), QStringLiteral("俄语")},
        {QStringLiteral("ita"), QStringLiteral("意大利语")},
        {QStringLiteral("por"), QStringLiteral("葡萄牙语")},
        {QStringLiteral("und"), QString()},
    };
    return names.value(code, code);
}

QString streamTitle(AVStream* stream)
{
    if (!stream)
        return QString();
    const AVDictionaryEntry* entry = av_dict_get(stream->metadata, "title", nullptr, 0);
    if (!entry || !entry->value)
        return QString();
    return QString::fromUtf8(entry->value);
}

QString codecName(AVCodecID id)
{
    const AVCodecDescriptor* descriptor = avcodec_descriptor_get(id);
    if (descriptor && descriptor->name)
        return QString::fromLatin1(descriptor->name);
    return QString::fromLatin1(avcodec_get_name(id));
}

QString audioTrackDisplayName(AVStream* stream, int ordinal)
{
    if (!stream)
        return QString();

    QStringList parts;
    parts << QStringLiteral("音轨 %1").arg(ordinal);

    const QString title = streamTitle(stream);
    const QString language = streamLanguage(stream);
    if (!title.isEmpty())
        parts << title;
    if (!language.isEmpty())
        parts << language;

    const QString codec = codecName(stream->codecpar->codec_id);
    if (!codec.isEmpty())
        parts << codec;

    const int channels = stream->codecpar->ch_layout.nb_channels;
    if (channels > 0)
        parts << QStringLiteral("%1声道").arg(channels);

    return parts.join(QStringLiteral(" · "));
}

double streamDuration(AVFormatContext* ctx, AVStream* stream)
{
    if (stream && stream->duration != AV_NOPTS_VALUE && stream->time_base.den > 0) {
        return static_cast<double>(stream->duration) * av_q2d(stream->time_base);
    }
    if (ctx && ctx->duration != AV_NOPTS_VALUE)
        return static_cast<double>(ctx->duration) / AV_TIME_BASE;
    return 0.0;
}

} // namespace FFmpegUtils
