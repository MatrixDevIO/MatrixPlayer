# ---------------------------------------------------------------------------
# MatrixPlayer - qmake 工程（与 CMakeLists.txt 保持同步）
#
# 用法（Qt Creator）：直接打开本文件，选择 MSVC 2022 64-bit 套件即可构建。
# 命令行：
#   qmake MatrixPlayer.pro
#   nmake release        (MSVC)
#   make -j8             (MinGW / Linux / macOS)
#
# 依赖目录可用环境变量覆盖：
#   FFMPEG_ROOT   FFmpeg 开发目录（包含 include / lib / bin）
#   SDL2_ROOT     SDL2 开发目录（包含 include / lib）
# ---------------------------------------------------------------------------

QT += core gui widgets opengl openglwidgets

TEMPLATE = app
TARGET = MatrixPlayer
CONFIG += c++17 warn_on
CONFIG -= app_bundle

DESTDIR = $$OUT_PWD/bin

DEFINES += SDL_MAIN_HANDLED
DEFINES += MATRIXPLAYER_HWACCEL=1

INCLUDEPATH += $$PWD/src

# ---------------------------------------------------------------------------
# 依赖路径
# ---------------------------------------------------------------------------
FFMPEG_ROOT = $$(FFMPEG_ROOT)
isEmpty(FFMPEG_ROOT): FFMPEG_ROOT = D:/Pocs/ffmpeg

SDL2_ROOT = $$(SDL2_ROOT)
isEmpty(SDL2_ROOT): SDL2_ROOT = D:/Pocs/_deps/SDL2

INCLUDEPATH += $$FFMPEG_ROOT/include

# ---------------------------------------------------------------------------
# 源文件
# ---------------------------------------------------------------------------
SOURCES += \
    src/main.cpp \
    src/core/FFmpegUtils.cpp \
    src/core/Demuxer.cpp \
    src/core/Decoder.cpp \
    src/core/VideoDecoder.cpp \
    src/core/AudioPlayer.cpp \
    src/core/VideoRender.cpp \
    src/core/SubtitleService.cpp \
    src/core/SubtitleOverlay.cpp \
    src/core/PlayerEngine.cpp \
    src/core/PlaylistManager.cpp \
    src/core/StreamServer.cpp \
    src/ui/Theme.cpp \
    src/ui/BrandLogo.cpp \
    src/ui/AdOverlay.cpp \
    src/ui/I18n.cpp \
    src/ui/IntroScreen.cpp \
    src/ui/IconButton.cpp \
    src/ui/SeekSlider.cpp \
    src/ui/VolumeSlider.cpp \
    src/ui/ControlBar.cpp \
    src/ui/TitleBar.cpp \
    src/ui/PlaylistPanel.cpp \
    src/ui/SettingsPanel.cpp \
    src/ui/Toast.cpp \
    src/ui/EmptyState.cpp \
    src/ui/FileDialog.cpp \
    src/ui/EpisodeDialog.cpp \
    src/ui/MainWindow.cpp \
    src/ui/WallpaperWindow.cpp \
    src/platform/WallpaperMode.cpp \
    src/platform/FileAssociations.cpp

HEADERS += \
    src/core/MediaTypes.h \
    src/core/PacketQueue.h \
    src/core/MediaClock.h \
    src/core/FFmpegUtils.h \
    src/core/Demuxer.h \
    src/core/Decoder.h \
    src/core/VideoDecoder.h \
    src/core/AudioPlayer.h \
    src/core/VideoRender.h \
    src/core/SubtitleService.h \
    src/core/SubtitleOverlay.h \
    src/core/PlayerEngine.h \
    src/core/PlaylistManager.h \
    src/core/StreamServer.h \
    src/ui/Theme.h \
    src/ui/BrandLogo.h \
    src/ui/AdOverlay.h \
    src/ui/I18n.h \
    src/ui/IntroScreen.h \
    src/ui/IconButton.h \
    src/ui/SeekSlider.h \
    src/ui/VolumeSlider.h \
    src/ui/ControlBar.h \
    src/ui/TitleBar.h \
    src/ui/PlaylistPanel.h \
    src/ui/SettingsPanel.h \
    src/ui/Toast.h \
    src/ui/EmptyState.h \
    src/ui/FileDialog.h \
    src/ui/EpisodeDialog.h \
    src/ui/MainWindow.h \
    src/ui/WallpaperWindow.h \
    src/platform/WallpaperMode.h \
    src/platform/FileAssociations.h

RESOURCES += resources/resources.qrc

# ---------------------------------------------------------------------------
# 平台配置
# ---------------------------------------------------------------------------
win32 {
    DEFINES += NOMINMAX
    RC_FILE = resources/app.rc

    INCLUDEPATH += $$SDL2_ROOT/include
    LIBS += -L$$FFMPEG_ROOT/lib \
            -lavformat -lavcodec -lavutil -lswscale -lswresample \
            -L$$SDL2_ROOT/lib/x64 -lSDL2 \
            -luser32 -lgdi32 -lshell32 -lwinmm -lole32 -ldwmapi

    msvc {
        QMAKE_CXXFLAGS += /utf-8 /permissive-
    }

    # 构建完成后：复制 FFmpeg / SDL2 运行库 + windeployqt
    FFMPEG_BIN = $$FFMPEG_ROOT/bin

    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$FFMPEG_BIN/avcodec*.dll)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$FFMPEG_BIN/avformat*.dll)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$FFMPEG_BIN/avutil*.dll)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$FFMPEG_BIN/swscale*.dll)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$FFMPEG_BIN/swresample*.dll)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$SDL2_ROOT/lib/x64/SDL2.dll)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$PWD/tools/yt-dlp.exe)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote(cmd /c xcopy /Y /I "$$shell_path($$FFMPEG_BIN/ffmpeg.exe)" "$$shell_path($$DESTDIR)") $$escape_expand(\n\t)
    QMAKE_POST_LINK += $$quote($$shell_path($$[QT_INSTALL_PREFIX]/bin/windeployqt.exe) --release --no-translations --no-system-d3d-compiler --no-opengl-sw $$shell_path($$DESTDIR/$${TARGET}.exe))
}

unix:!macx {
    INCLUDEPATH += /usr/include/SDL2
    LIBS += -lavformat -lavcodec -lavutil -lswscale -lswresample -lSDL2
}

macx {
    INCLUDEPATH += /opt/homebrew/include
    LIBS += -L/opt/homebrew/lib \
            -lavformat -lavcodec -lavutil -lswscale -lswresample -lSDL2 \
            -framework VideoToolbox -framework CoreMedia -framework CoreVideo

    QMAKE_POST_LINK += $$quote(macdeployqt $$shell_path($$DESTDIR/$${TARGET}.app))
}
