# FindFFmpeg.cmake
# Locates FFmpeg headers and shared libraries and defines imported targets:
#   FFmpeg::avformat FFmpeg::avcodec FFmpeg::avutil FFmpeg::swscale FFmpeg::swresample
#
# Hints (in order):
#   -DFFMPEG_ROOT=<prefix>          (e.g. D:/Pocs/ffmpeg)
#   environment FFMPEG_ROOT
#   common system prefixes (/usr, /usr/local, /opt/homebrew, /opt/local)
#
# On Windows the layout is expected to be <root>/include, <root>/lib, <root>/bin.
# The resulting variable FFMPEG_BIN_DIR points at the runtime DLL directory.

set(_FFMPEG_COMPONENTS avformat avcodec avutil swscale swresample)

set(_ffmpeg_hints
    ${FFMPEG_ROOT}
    $ENV{FFMPEG_ROOT}
    /usr
    /usr/local
    /opt/homebrew
    /opt/local
)

find_path(FFMPEG_INCLUDE_DIR
    NAMES libavformat/avformat.h
    HINTS ${_ffmpeg_hints}
    PATH_SUFFIXES include
    DOC "FFmpeg include directory"
)

if(FFMPEG_INCLUDE_DIR)
    get_filename_component(_ffmpeg_prefix "${FFMPEG_INCLUDE_DIR}" DIRECTORY)
    set(FFMPEG_BIN_DIR "${_ffmpeg_prefix}/bin" CACHE PATH "FFmpeg runtime DLL directory")
endif()

set(_ffmpeg_found TRUE)

if(NOT FFMPEG_INCLUDE_DIR)
    set(_ffmpeg_found FALSE)
endif()

foreach(_component IN LISTS _FFMPEG_COMPONENTS)
    find_library(FFMPEG_${_component}_LIBRARY
        NAMES ${_component}
        HINTS ${_ffmpeg_hints}
        PATH_SUFFIXES lib lib64
        DOC "FFmpeg ${_component} library"
    )
    if(NOT FFMPEG_${_component}_LIBRARY)
        set(_ffmpeg_found FALSE)
    endif()
endforeach()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(FFmpeg
    REQUIRED_VARS
        FFMPEG_INCLUDE_DIR
        FFMPEG_avformat_LIBRARY
        FFMPEG_avcodec_LIBRARY
        FFMPEG_avutil_LIBRARY
        FFMPEG_swscale_LIBRARY
        FFMPEG_swresample_LIBRARY
)

if(FFmpeg_FOUND)
    foreach(_component IN LISTS _FFMPEG_COMPONENTS)
        if(NOT TARGET FFmpeg::${_component})
            add_library(FFmpeg::${_component} UNKNOWN IMPORTED)
            set_target_properties(FFmpeg::${_component} PROPERTIES
                IMPORTED_LOCATION "${FFMPEG_${_component}_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
            )
            if(WIN32)
                set_target_properties(FFmpeg::${_component} PROPERTIES
                    IMPORTED_IMPLIB "${FFMPEG_${_component}_LIBRARY}"
                )
            endif()
        endif()
    endforeach()
    set(FFMPEG_INCLUDE_DIRS "${FFMPEG_INCLUDE_DIR}")
    set(FFMPEG_LIBRARIES
        ${FFMPEG_avformat_LIBRARY}
        ${FFMPEG_avcodec_LIBRARY}
        ${FFMPEG_avutil_LIBRARY}
        ${FFMPEG_swscale_LIBRARY}
        ${FFMPEG_swresample_LIBRARY}
    )
endif()

mark_as_advanced(
    FFMPEG_INCLUDE_DIR
    FFMPEG_avformat_LIBRARY
    FFMPEG_avcodec_LIBRARY
    FFMPEG_avutil_LIBRARY
    FFMPEG_swscale_LIBRARY
    FFMPEG_swresample_LIBRARY
)
