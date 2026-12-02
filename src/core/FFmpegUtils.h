#pragma once

#include <QString>

#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace FFmpegUtils {

void init();

std::string errorString(int errorCode);

// "01:23:45" / "12:34"
QString formatTime(qint64 milliseconds);

// "01:23:45.678" for debug overlays
QString formatTimePrecise(double seconds);

QString streamLanguage(AVStream* stream);
QString streamTitle(AVStream* stream);
QString codecName(AVCodecID id);

// Display name such as "音轨 2 · 日语 · aac"
QString audioTrackDisplayName(AVStream* stream, int ordinal);

// Duration of a stream in seconds, or 0 when unknown.
double streamDuration(AVFormatContext* ctx, AVStream* stream);

} // namespace FFmpegUtils
