#include "core/MusicMetadata.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QUrl>

namespace {

// 封面过大时先缩一次，避免把几千万像素的扫描图留在内存里。
constexpr int MaxCoverSide = 1400;

QString dictValue(AVDictionary* dict, const char* key)
{
    if (!dict)
        return QString();
    const AVDictionaryEntry* entry = av_dict_get(dict, key, nullptr, 0);
    if (!entry || !entry->value)
        return QString();
    return QString::fromUtf8(entry->value).trimmed();
}

QImage downscaleCover(const QImage& image)
{
    if (image.isNull())
        return image;
    if (image.width() <= MaxCoverSide && image.height() <= MaxCoverSide)
        return image;
    return image.scaled(MaxCoverSide, MaxCoverSide, Qt::KeepAspectRatio,
                        Qt::SmoothTransformation);
}

// 内嵌封面：MP3 / FLAC / M4A 通常把 APIC 作为 attached_pic 放进独立流。
QImage decodeAttachedPicture(AVStream* stream)
{
    if (!stream || !stream->attached_pic.data || stream->attached_pic.size <= 0)
        return QImage();

    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec)
        return QImage();

    AVCodecContext* context = avcodec_alloc_context3(codec);
    AVFrame* frame = av_frame_alloc();
    QImage image;
    if (context && frame && avcodec_parameters_to_context(context, stream->codecpar) >= 0 &&
        avcodec_open2(context, codec, nullptr) >= 0) {
        if (avcodec_send_packet(context, &stream->attached_pic) >= 0 &&
            avcodec_receive_frame(context, frame) >= 0 && frame->width > 0 &&
            frame->height > 0) {
            image = QImage(frame->width, frame->height, QImage::Format_RGB32);
            if (!image.isNull()) {
                uint8_t* destination[4] = { image.bits(), nullptr, nullptr, nullptr };
                const int strides[4] = { static_cast<int>(image.bytesPerLine()), 0, 0, 0 };
                SwsContext* scaler = sws_getContext(
                    frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
                    frame->width, frame->height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr,
                    nullptr, nullptr);
                if (scaler) {
                    sws_scale(scaler, frame->data, frame->linesize, 0, frame->height,
                              destination, strides);
                    sws_freeContext(scaler);
                } else {
                    image = QImage();
                }
            }
        }
    }

    if (frame)
        av_frame_free(&frame);
    if (context)
        avcodec_free_context(&context);
    return downscaleCover(image);
}

// 没有内嵌封面时，按常见命名在同目录找一张封面图。
QImage loadSidecarCover(const QString& path)
{
    const QUrl url(path);
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("http") || scheme == QStringLiteral("https"))
        return QImage();

    const QFileInfo info(path);
    if (!info.isFile())
        return QImage();

    const QStringList stems = {
        QStringLiteral("cover"),  QStringLiteral("folder"), QStringLiteral("front"),
        QStringLiteral("album"),  QStringLiteral("albumart"),
        info.completeBaseName(),
    };
    const QStringList suffixes = { QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                   QStringLiteral("png"), QStringLiteral("webp") };
    const QDir dir = info.dir();
    for (const QString& stem : stems) {
        for (const QString& suffix : suffixes) {
            const QFileInfo candidate(dir.filePath(stem + QLatin1Char('.') + suffix));
            if (!candidate.isFile())
                continue;
            const QImage image(candidate.absoluteFilePath());
            if (!image.isNull())
                return downscaleCover(image);
        }
    }
    return QImage();
}

} // namespace

namespace MusicMetadataReader {

MusicMetadata read(const QString& path)
{
    MusicMetadata metadata;
    if (path.trimmed().isEmpty())
        return metadata;

    AVFormatContext* format = nullptr;
    const QByteArray encoded = path.toUtf8();
    AVDictionary* options = nullptr;
    // 网络音频只要标签，限制探测体积避免为了封面把整个文件拉下来。
    av_dict_set(&options, "probesize", "4000000", 0);
    av_dict_set(&options, "analyzeduration", "2000000", 0);

    if (avformat_open_input(&format, encoded.constData(), nullptr, &options) < 0) {
        av_dict_free(&options);
        metadata.cover = loadSidecarCover(path);
        return metadata;
    }
    av_dict_free(&options);

    avformat_find_stream_info(format, nullptr);

    AVDictionary* tags = format->metadata;
    metadata.title = dictValue(tags, "title");
    metadata.artist = dictValue(tags, "artist");
    metadata.album = dictValue(tags, "album");
    metadata.year = dictValue(tags, "date");
    if (metadata.year.isEmpty())
        metadata.year = dictValue(tags, "year");
    metadata.genre = dictValue(tags, "genre");

    for (unsigned i = 0; i < format->nb_streams; ++i) {
        AVStream* stream = format->streams[i];
        if (!stream)
            continue;
        if (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) {
            if (metadata.cover.isNull())
                metadata.cover = decodeAttachedPicture(stream);
            continue;
        }
        // 部分容器把标签放在音频流上，格式级没有时补一次。
        if (stream->codecpar && stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            if (metadata.title.isEmpty())
                metadata.title = dictValue(stream->metadata, "title");
            if (metadata.artist.isEmpty())
                metadata.artist = dictValue(stream->metadata, "artist");
            if (metadata.album.isEmpty())
                metadata.album = dictValue(stream->metadata, "album");
            if (metadata.year.isEmpty())
                metadata.year = dictValue(stream->metadata, "date");
        }
    }

    avformat_close_input(&format);

    if (metadata.cover.isNull())
        metadata.cover = loadSidecarCover(path);
    return metadata;
}

} // namespace MusicMetadataReader
