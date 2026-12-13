#pragma once

#include <QImage>
#include <QString>

// 音乐文件的可读标签与封面：用于音乐播放模式的曲目信息展示。
struct MusicMetadata {
    QString title;
    QString artist;
    QString album;
    QString year;
    QString genre;
    QImage cover;

    bool isEmpty() const { return title.isEmpty() && artist.isEmpty() && album.isEmpty(); }
};

namespace MusicMetadataReader {

// 只读打开文件并取出标签 / 内嵌封面，不解码音频。可能耗时（网络地址 / 慢盘），
// 调用方应放在后台线程。同目录的 cover.jpg / folder.jpg 等作为无内嵌封面时的回退。
MusicMetadata read(const QString& path);

} // namespace MusicMetadataReader
