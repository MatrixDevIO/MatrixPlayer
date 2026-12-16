cmake_minimum_required(VERSION 3.20)

project(MatrixPlayer VERSION 1.0.9 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(MATRIXPLAYER_HWACCEL "Build with hardware decoding support" ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network)
find_package(FFmpeg REQUIRED COMPONENTS avformat avcodec avutil swscale swresample)
find_package(SDL2 REQUIRED)

set(MATRIXPLAYER_SOURCES
    src/main.cpp

    src/core/MediaTypes.h
    src/core/PacketQueue.h
    src/core/MediaClock.h
    src/core/FFmpegUtils.h
    src/core/FFmpegUtils.cpp
    src/core/Demuxer.h
    src/core/Demuxer.cpp
    src/core/Decoder.h
    src/core/Decoder.cpp
    src/core/VideoDecoder.h
    src/core/VideoDecoder.cpp
    src/core/AudioPlayer.h
    src/core/AudioPlayer.cpp
    src/core/VideoRender.h
    src/core/VideoRender.cpp
    src/core/SubtitleService.h
    src/core/SubtitleService.cpp
    src/core/SubtitleOverlay.h
    src/core/SubtitleOverlay.cpp
    src/core/PlayerEngine.h
    src/core/PlayerEngine.cpp
    src/core/PlaylistManager.h
    src/core/PlaylistManager.cpp
    src/core/UrlResolver.h
    src/core/UrlResolver.cpp
    src/core/StreamServer.h
    src/core/StreamServer.cpp
    src/core/TorrentEngine.h
    src/core/TorrentEngine.cpp
    src/core/Dht.h
    src/core/Dht.cpp
    src/core/ArchiveEngine.h
    src/core/ArchiveEngine.cpp

    src/ui/Theme.h
    src/ui/Theme.cpp
    src/ui/BrandLogo.h
    src/ui/BrandLogo.cpp
    src/ui/AdOverlay.h
    src/ui/AdOverlay.cpp
    src/ui/I18n.h
    src/ui/I18n.cpp
    src/ui/IntroScreen.h
    src/ui/IntroScreen.cpp
    src/ui/IconButton.h
    src/ui/IconButton.cpp
    src/ui/SeekSlider.h
    src/ui/SeekSlider.cpp
    src/ui/VolumeSlider.h
    src/ui/VolumeSlider.cpp
    src/ui/ControlBar.h
    src/ui/ControlBar.cpp
    src/ui/TitleBar.h
    src/ui/TitleBar.cpp
    src/ui/ImageView.h
    src/ui/ImageView.cpp
    src/ui/ImageToolBar.h
    src/ui/ImageToolBar.cpp
    src/ui/PlaylistPanel.h
    src/ui/PlaylistPanel.cpp
    src/ui/SettingsPanel.h
    src/ui/SettingsPanel.cpp
    src/ui/Toast.h
    src/ui/Toast.cpp
    src/ui/EmptyState.h
    src/ui/EmptyState.cpp
    src/ui/FileDialog.h
    src/ui/FileDialog.cpp
    src/ui/EpisodeDialog.h
    src/ui/EpisodeDialog.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/WallpaperWindow.h
    src/ui/WallpaperWindow.cpp
    src/platform/WallpaperMode.h
    src/platform/WallpaperMode.cpp
    src/platform/FileAssociations.h
    src/platform/FileAssociations.cpp

    resources/resources.qrc
)

add_executable(MatrixPlayer WIN32 MACOSX_BUNDLE ${MATRIXPLAYER_SOURCES})

if(WIN32)
    target_sources(MatrixPlayer PRIVATE resources/app.rc)
endif()

target_include_directories(MatrixPlayer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(MatrixPlayer PRIVATE
    SDL_MAIN_HANDLED
)

if(MATRIXPLAYER_HWACCEL)
    target_compile_definitions(MatrixPlayer PRIVATE MATRIXPLAYER_HWACCEL=1)
endif()

target_link_libraries(MatrixPlayer PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::Network
    FFmpeg::avformat
    FFmpeg::avcodec
    FFmpeg::avutil
    FFmpeg::swscale
    FFmpeg::swresample
    SDL2::SDL2
)

if(MSVC)
    target_compile_options(MatrixPlayer PRIVATE /utf-8 /W3 /permissive-)
endif()

if(WIN32)
    target_link_libraries(MatrixPlayer PRIVATE dwmapi shell32)
    target_compile_definitions(MatrixPlayer PRIVATE NOMINMAX)
endif()

# ---------------------------------------------------------------------------
# Windows: copy runtime DLLs next to the executable so it can be launched from
# the build tree directly.
# ---------------------------------------------------------------------------
if(WIN32)
    set(_runtime_dlls "")
    if(FFMPEG_BIN_DIR)
        file(GLOB _ffmpeg_dlls
            "${FFMPEG_BIN_DIR}/avcodec*.dll"
            "${FFMPEG_BIN_DIR}/avformat*.dll"
            "${FFMPEG_BIN_DIR}/avutil*.dll"
            "${FFMPEG_BIN_DIR}/swscale*.dll"
            "${FFMPEG_BIN_DIR}/swresample*.dll")
        list(APPEND _runtime_dlls ${_ffmpeg_dlls})
    endif()
    if(TARGET SDL2::SDL2)
        get_target_property(_sdl2_dll SDL2::SDL2 IMPORTED_LOCATION_RELEASE)
        if(NOT _sdl2_dll)
            get_target_property(_sdl2_dll SDL2::SDL2 IMPORTED_LOCATION)
        endif()
        if(_sdl2_dll AND _sdl2_dll MATCHES "\\.dll$")
            list(APPEND _runtime_dlls "${_sdl2_dll}")
        endif()
    endif()

    if(_runtime_dlls)
        add_custom_command(TARGET MatrixPlayer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${_runtime_dlls} $<TARGET_FILE_DIR:MatrixPlayer>
            COMMENT "Copying FFmpeg / SDL2 runtime DLLs")
    endif()

    # yt-dlp 负责把 YouTube 公开视频解析为可播放直链，随应用一起部署。
    add_custom_command(TARGET MatrixPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/yt-dlp.exe"
                "$<TARGET_FILE_DIR:MatrixPlayer>/yt-dlp.exe"
        COMMENT "Copying yt-dlp")

    # 7-Zip 命令行负责压缩包（zip / rar / 7z）的目录读取与单文件解压。
    add_custom_command(TARGET MatrixPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/7zip/7z.exe"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/7zip/7z.dll"
                "$<TARGET_FILE_DIR:MatrixPlayer>"
        COMMENT "Copying 7-Zip command line")
    add_custom_command(TARGET MatrixPlayer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/7zip/License.txt"
                "$<TARGET_FILE_DIR:MatrixPlayer>/7-Zip-License.txt"
        COMMENT "Copying 7-Zip license")

    # 没有音视频合流格式时，yt-dlp 需要 ffmpeg.exe 下载后合并为本地文件。
    if(FFMPEG_BIN_DIR AND EXISTS "${FFMPEG_BIN_DIR}/ffmpeg.exe")
        add_custom_command(TARGET MatrixPlayer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${FFMPEG_BIN_DIR}/ffmpeg.exe"
                    "$<TARGET_FILE_DIR:MatrixPlayer>/ffmpeg.exe"
            COMMENT "Copying ffmpeg executable")
    endif()

    # windeployqt: keep the build tree directly runnable (Qt DLLs + plugins).
    get_filename_component(_qt_root "${Qt6_DIR}/../../.." ABSOLUTE)
    get_filename_component(_sdl2_root "${SDL2_DIR}/.." ABSOLUTE)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_root}/bin")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET MatrixPlayer POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --release --no-translations
                    --no-system-d3d-compiler --no-opengl-sw
                    "$<TARGET_FILE:MatrixPlayer>"
            COMMENT "Deploying Qt runtime with windeployqt")

        # 生成可独立分发的目录，安装器直接复用该目录。
        add_custom_target(deploy
            COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                    -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/deploy.ps1"
                    -BuildDir "${CMAKE_BINARY_DIR}"
                    -DistDir "${CMAKE_CURRENT_SOURCE_DIR}/dist/MatrixPlayer"
                    -QtDir "${_qt_root}"
                    -FfmpegBin "${FFMPEG_BIN_DIR}"
                    -Sdl2Dir "${_sdl2_root}"
                    -SourceExe "$<TARGET_FILE:MatrixPlayer>"
            DEPENDS MatrixPlayer
            COMMENT "Collecting standalone runtime into dist/MatrixPlayer")
    endif()
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
install(TARGETS MatrixPlayer
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION bin
)

if(WIN32 AND _runtime_dlls)
    install(FILES ${_runtime_dlls} DESTINATION bin)
endif()

# ---------------------------------------------------------------------------
# macOS bundle info
# ---------------------------------------------------------------------------
set_target_properties(MatrixPlayer PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Matrix Player"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.matrixplayer.app"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
)

# ---------------------------------------------------------------------------
# 开发用探针：命令行验证种子引擎（默认关闭，不影响正式构建）
# ---------------------------------------------------------------------------
option(MATRIXPLAYER_TORRENT_PROBE "Build console probe for TorrentEngine" OFF)
if(MATRIXPLAYER_TORRENT_PROBE)
    add_executable(torrent_probe
        tools/torrent_probe.cpp
        src/core/TorrentEngine.cpp
        src/core/TorrentEngine.h
        src/core/Dht.cpp
        src/core/Dht.h
        src/core/StreamServer.cpp
        src/core/StreamServer.h
    )
    target_include_directories(torrent_probe PRIVATE src)
    target_link_libraries(torrent_probe PRIVATE Qt6::Core Qt6::Network)
endif()

# ---------------------------------------------------------------------------
# 开发用探针：命令行跑一遍站点解析，确认能拿到可播放地址（默认关闭）
# ---------------------------------------------------------------------------
option(MATRIXPLAYER_RESOLVE_PROBE "Build console probe for UrlResolver" OFF)
if(MATRIXPLAYER_RESOLVE_PROBE)
    add_executable(resolve_probe
        tools/resolve_probe.cpp
        src/core/UrlResolver.cpp
        src/core/UrlResolver.h
        src/core/StreamServer.cpp
        src/core/StreamServer.h
        src/core/PlaylistManager.cpp
        src/core/PlaylistManager.h
    )
    target_include_directories(resolve_probe PRIVATE src)
    target_link_libraries(resolve_probe PRIVATE Qt6::Core Qt6::Network Qt6::Gui)
endif()

# ---------------------------------------------------------------------------
# 开发用预览：把品牌图形按多个尺寸渲染成 PNG 检查（默认关闭）
# ---------------------------------------------------------------------------
option(MATRIXPLAYER_LOGO_PREVIEW "Build logo preview renderer" OFF)
if(MATRIXPLAYER_LOGO_PREVIEW)
    add_executable(logo_preview
        tools/logo_preview.cpp
        src/ui/BrandLogo.cpp
        src/ui/BrandLogo.h
    )
    target_include_directories(logo_preview PRIVATE src)
    target_link_libraries(logo_preview PRIVATE Qt6::Core Qt6::Gui)
endif()
