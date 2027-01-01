cmake_minimum_required(VERSION 3.13)

# ------------------------------------------------------------------------------
# Toolchain
# ------------------------------------------------------------------------------
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{DEVKITPRO})
        set(DEVKITPRO $ENV{DEVKITPRO})
        set(CMAKE_TOOLCHAIN_FILE
            "$ENV{DEVKITPRO}/cmake/Switch.cmake"
            CACHE PATH "toolchain file")
    else()
        message(FATAL_ERROR "Please define DEVKITPRO to point to your SDK path!")
    endif()
endif()

project(renpy-switch C CXX)

set(SWITCH_APP_NAME "Ren'Py")
set(SWITCH_AUTHOR   "SnepOMatic")
set(SWITCH_VERSION  "8.6.2")

# ------------------------------------------------------------------------------
# Build type
# ------------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# ------------------------------------------------------------------------------
# Compile definitions (Python / Switch)
# ------------------------------------------------------------------------------
add_compile_definitions(
    __SWITCH__
    Py_NO_ENABLE_SHARED
    _GNU_SOURCE
    SSIZE_MAX=__LONG_MAX__
    # main.c owns main(); keep SDL_main.h (if anything includes it) from renaming it.
    # Ren'Py's setup.py sets this for renpy.pygame.display too.
    SDL_MAIN_HANDLED
)


# ------------------------------------------------------------------------------
# Compiler flags
# ------------------------------------------------------------------------------
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(C_FLAGS
    -DFRIBIDI_ENTRY=
    -DHAVE_CONFIG_H=1
							  
					
)

set(OPT_FLAGS
    # -O2 rather than -Ofast: GCC 16.1.0 (devkitA64) segfaults (ICE) in the -O3/-Ofast
    # value-numbering passes (fre/pre) on Ren'Py's huge Cython-generated .c files, and
    # -Ofast's -ffast-math can subtly change FP results. -O2 is well-tested, uses much
    # less compiler memory, and the runtime difference is negligible (GPU-bound).
    -O2
    -fsingle-precision-constant
    -fno-common
)

# ------------------------------------------------------------------------------
# Include paths
# ------------------------------------------------------------------------------
set(INCLUDES
    ${DEVKITPRO}/portlibs/switch/include/python3.13
    ${DEVKITPRO}/portlibs/switch/include/fribidi
    include
    include/module
	include/module/libhydrogen/impl
    include/module/src
    include/module/pygame_sdl2
    include/module/pygame_sdl2/src
	# Add these paths:
    ${DEVKITPRO}/portlibs/switch/include
    /usr/include/python3.13
    /usr/local/include/python3.13
    # Path to generated pygame_sdl2 header files
    ${CMAKE_CURRENT_SOURCE_DIR}/pygame_sdl2-source/build/lib.linux-x86_64-3.13/pygame_sdl2
    ${CMAKE_CURRENT_SOURCE_DIR}/pygame_sdl2-source/src
	${DEVKITPRO}/portlibs/switch/include
	${CMAKE_SOURCE_DIR}/source
)

# ------------------------------------------------------------------------------
# Sources
# ------------------------------------------------------------------------------
set(SOURCES
    source/main.c
	source/video_player.c
    source/module/IMG_savepng.c
    source/module/SDL2_rotozoom.c
    source/module/SDL_gfxPrimitives.c
    source/module/_renpy.c
    source/module/_renpybidi.c
    source/module/alphablit.c
    source/module/core.c
    source/module/ffmedia.c
    source/module/ftsupport.c
    source/module/pygame_sdl2.color.c
    source/module/pygame_sdl2.controller.c
    source/module/pygame_sdl2.display.c
    source/module/pygame_sdl2.draw.c
    source/module/pygame_sdl2.error.c
    source/module/pygame_sdl2.event.c
    source/module/pygame_sdl2.font.c
    source/module/pygame_sdl2.gfxdraw.c
    source/module/pygame_sdl2.image.c
    source/module/pygame_sdl2.joystick.c
    source/module/pygame_sdl2.key.c
    source/module/pygame_sdl2.locals.c
    source/module/pygame_sdl2.mixer.c
    source/module/pygame_sdl2.mixer_music.c
    source/module/pygame_sdl2.mouse.c
    source/module/pygame_sdl2.power.c
    source/module/pygame_sdl2.pygame_time.c
    source/module/pygame_sdl2.rect.c
    source/module/pygame_sdl2.render.c
    source/module/pygame_sdl2.rwobject.c
    source/module/pygame_sdl2.scrap.c
    source/module/pygame_sdl2.surface.c
    source/module/pygame_sdl2.transform.c
    source/module/renpy.audio.renpysound.c
	source/module/renpy.audio.filter.c
    source/module/renpy.display.accelerator.c
    source/module/renpy.display.matrix.c
    source/module/renpy.display.render.c
	source/module/renpy.encryption.c
    source/module/renpy.gl.gldraw.c
    source/module/renpy.gl.glenviron_shader.c
    source/module/renpy.gl.glrtt_copy.c
    source/module/renpy.gl.glrtt_fbo.c
    source/module/renpy.gl.gltexture.c
    source/module/renpy.pydict.c
    source/module/renpy.style.c
    source/module/renpy.styledata.style_activate_functions.c
    source/module/renpy.styledata.style_functions.c
    source/module/renpy.styledata.style_hover_functions.c
    source/module/renpy.styledata.style_idle_functions.c
    source/module/renpy.styledata.style_insensitive_functions.c
    source/module/renpy.styledata.style_selected_activate_functions.c
    source/module/renpy.styledata.style_selected_functions.c
    source/module/renpy.styledata.style_selected_hover_functions.c
    source/module/renpy.styledata.style_selected_idle_functions.c
    source/module/renpy.styledata.style_selected_insensitive_functions.c
    source/module/renpy.styledata.styleclass.c
    source/module/renpy.styledata.stylesets.c
    source/module/renpy.text.ftfont.c
    source/module/renpy.text.textsupport.c
    source/module/renpy.text.texwrap.c
    source/module/renpysound_core.c
    source/module/ttgsubtable.c
    source/module/write_jpeg.c
    source/module/write_png.c
    source/module/renpybidicore.c

							
    source/module/renpy.gl2.gl2draw.c
    source/module/renpy.gl2.gl2mesh.c
    source/module/renpy.gl2.gl2mesh2.c
    source/module/renpy.gl2.gl2mesh3.c
    source/module/renpy.gl2.gl2model.c
    source/module/renpy.gl2.gl2polygon.c
    source/module/renpy.gl2.gl2shader.c
    source/module/renpy.gl2.gl2texture.c
    source/module/renpy.uguu.gl.c
    source/module/renpy.uguu.uguu.c
    
    source/module/renpy.lexersupport.c
    source/module/renpy.display.quaternion.c
)

# ------------------------------------------------------------------------------
# pkg-config
# ------------------------------------------------------------------------------
find_package(PkgConfig REQUIRED)
set(pkgcfg_lib_FREETYPE2_nx /opt/devkitpro/libnx/lib/libnx.a)
set(pkgcfg_lib_LIBAVFILTER_nx /opt/devkitpro/libnx/lib/libnx.a)
set(pkgcfg_lib_LIBAVFORMAT_nx /opt/devkitpro/libnx/lib/libnx.a)
set(pkgcfg_lib_EGL_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/pic/libm.a)
set(pkgcfg_lib_FREETYPE2_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/pic/libm.a)
set(pkgcfg_lib_GLAPI_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/pic/libm.a)
set(pkgcfg_lib_GLESV2_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/pic/libm.a)
set(pkgcfg_lib_LIBAVCODEC_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/libm.a)
set(pkgcfg_lib_LIBAVFILTER_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/libm.a)
set(pkgcfg_lib_LIBAVFORMAT_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/libm.a)
set(pkgcfg_lib_LIBAVUTIL_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/libm.a)
set(pkgcfg_lib_LIBSWRESAMPLE_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/libm.a)
set(pkgcfg_lib_LIBSWSCALE_m /opt/devkitpro/devkitA64/aarch64-none-elf/lib/libm.a)
set(pkgcfg_lib_LIBDRM_NOUVEAU_drm_nouveau /opt/devkitpro/portlibs/switch/lib/libdrm_nouveau.a)

# ---- SDL3 + SDL3_image (Ren'Py 8.6 runs on SDL3) ---------------------------------------
# SDL3: the Switch fork (../../SDL3, build-switch.sh), installed into portlibs.
# SDL3_image: built by build_sdl3_image_switch.sh into deps/sdl3_image (project-local,
# like the old AVIF SDL2_image). Both install CMake package configs whose static targets
# carry their own dependency lists (EGL/glapi/drm_nouveau/nx; webp/avif/dav1d/png/...),
# so CMake orders the archives correctly without hand-written link lines.
find_package(SDL3 CONFIG REQUIRED)
set(SWITCH_SDL3_IMAGE_PREFIX "${CMAKE_SOURCE_DIR}/deps/sdl3_image" CACHE PATH
    "Prefix of the locally built SDL3_image (see build_sdl3_image_switch.sh)")
# Point at the config directories directly: the Switch toolchain only searches for
# packages under portlibs, and deps/ is outside it. libavif's config is the small one
# build_sdl3_image_switch.sh writes (devkitPro's libavif has only pkg-config).
set(SDL3_image_DIR "${SWITCH_SDL3_IMAGE_PREFIX}/lib/cmake/SDL3_image")
# libavif_DIR and the webp library paths (devkitPro's libwebp lacks demux/mux, so the
# script may have built them locally), as the script recorded them.
include("${SWITCH_SDL3_IMAGE_PREFIX}/lib/cmake/switch-sdl3-image-hints.cmake" OPTIONAL)
find_package(SDL3_image CONFIG)
if(NOT SDL3_image_FOUND)
    message(FATAL_ERROR "SDL3_image not found in ${SWITCH_SDL3_IMAGE_PREFIX}. "
                        "Run build_sdl3_image_switch.sh first.")
endif()
message(STATUS "SDL3 ${SDL3_VERSION}, SDL3_image ${SDL3_image_VERSION} (${SWITCH_SDL3_IMAGE_PREFIX})")

pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
pkg_check_modules(FREETYPE2 REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(GLAPI REQUIRED IMPORTED_TARGET glapi)
pkg_check_modules(GLESV2 REQUIRED IMPORTED_TARGET glesv2)
pkg_check_modules(LIBAVCODEC REQUIRED IMPORTED_TARGET libavcodec)
pkg_check_modules(LIBAVFILTER REQUIRED IMPORTED_TARGET libavfilter)
pkg_check_modules(LIBAVFORMAT REQUIRED IMPORTED_TARGET libavformat)
pkg_check_modules(LIBAVUTIL REQUIRED IMPORTED_TARGET libavutil)
pkg_check_modules(LIBDRM_NOUVEAU REQUIRED IMPORTED_TARGET libdrm_nouveau)
pkg_check_modules(LIBSWRESAMPLE REQUIRED IMPORTED_TARGET libswresample)
pkg_check_modules(LIBSWSCALE REQUIRED IMPORTED_TARGET libswscale)
# FreeType with WOFF2 (Brotli), from build_freetype_switch.sh: Ren'Py 8.6's built-in
# fonts are WOFF2 and devkitPro's freetype can't read them. Falls back to the portlib
# (no WOFF2: text using those fonts fails) if deps/freetype hasn't been built.
set(SWITCH_FREETYPE_PREFIX "${CMAKE_SOURCE_DIR}/deps/freetype" CACHE PATH
    "Prefix of the locally built FreeType (see build_freetype_switch.sh)")
if(EXISTS "${SWITCH_FREETYPE_PREFIX}/libs.cmake")
    include("${SWITCH_FREETYPE_PREFIX}/libs.cmake")
    set(SWITCH_FREETYPE_INCLUDE "${SWITCH_FREETYPE_PREFIX}/include/freetype2")
    message(STATUS "FreeType: local WOFF2-capable build in ${SWITCH_FREETYPE_PREFIX}")
else()
    set(SWITCH_FREETYPE_LIBS PkgConfig::FREETYPE2)
    set(SWITCH_FREETYPE_INCLUDE "")
    message(WARNING "FreeType: deps/freetype not built; using the portlib, which can't "
                    "read WOFF2 (Ren'Py 8.6's built-in fonts). Run build_freetype_switch.sh.")
endif()

# Assimp: Ren'Py's 3D models (renpy.gl2.assimp), from build_assimp_switch.sh.
set(SWITCH_ASSIMP_PREFIX "${CMAKE_SOURCE_DIR}/deps/assimp" CACHE PATH
    "Prefix of the locally built Assimp (see build_assimp_switch.sh)")
if(NOT EXISTS "${SWITCH_ASSIMP_PREFIX}/lib/libassimp.a")
    message(FATAL_ERROR "Assimp not found in ${SWITCH_ASSIMP_PREFIX}. Run build_assimp_switch.sh first.")
endif()

# harfbuzz: Ren'Py's ftfont/hbfont. (With SDL2 it came in through SDL2_ttf.)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)
pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)

# ---- FIX: pkg-config uses $(DEVKITPRO) which CMake cannot expand ----
get_target_property(_drm_includes PkgConfig::LIBDRM_NOUVEAU INTERFACE_INCLUDE_DIRECTORIES)

if(_drm_includes)
    set(_fixed_includes "")
    foreach(dir IN LISTS _drm_includes)
        if(dir MATCHES "\\$\\(DEVKITPRO\\)")
            string(REPLACE "\$(DEVKITPRO)" "${DEVKITPRO}" dir "${dir}")
        endif()
        list(APPEND _fixed_includes "${dir}")
    endforeach()

    set_target_properties(PkgConfig::LIBDRM_NOUVEAU PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${_fixed_includes}"
    )
endif()

# ------------------------------------------------------------------------------
# Executable
# ------------------------------------------------------------------------------
# Glob the gathered sources (overrides the stale hardcoded SOURCES list above).
file(GLOB SOURCES
    ${CMAKE_SOURCE_DIR}/source/main.c
    ${CMAKE_SOURCE_DIR}/source/video_player.c
    ${CMAKE_SOURCE_DIR}/source/module/*.c
    ${CMAKE_SOURCE_DIR}/source/module/*.cc
)

add_executable(renpy-switch
    ${SOURCES}
)

set_target_properties(renpy-switch PROPERTIES
    LINKER_LANGUAGE CXX
)

# Layout: flat include/module + libhydrogen subdirs + portlibs headers.
list(APPEND INCLUDES
    # Cython's generated headers, at their paths (<renpy/pygame/surface_api.h>), and
    # renpy_static_modules.h; written by make_static_modules.py.
    include/gen
    ${DEVKITPRO}/portlibs/switch/include/harfbuzz
    ${DEVKITPRO}/portlibs/switch/include/freetype2
    include/module/libhydrogen
    include/module/libhydrogen/impl
    include/module/libhydrogen/impl/random
    source/module
    # original source trees, so path-qualified includes ("pygame/x.h",
    # "renpy/x.h", cython *_api.h) resolve against the real structure
    ${CMAKE_SOURCE_DIR}/renpy-source/src
    ${CMAKE_SOURCE_DIR}/renpy-source/src/libhydrogen
    ${CMAKE_SOURCE_DIR}/renpy-source/src/libhydrogen/impl
    ${CMAKE_SOURCE_DIR}/renpy-source/src/libhydrogen/impl/random
    ${CMAKE_SOURCE_DIR}/renpy-source
    ${CMAKE_SOURCE_DIR}/renpy-source/tmp/gen
)

target_include_directories(renpy-switch PRIVATE ${INCLUDES} ${SWITCH_ASSIMP_PREFIX}/include)
# The local FreeType's headers must win over portlibs/include/freetype2 in INCLUDES.
if(SWITCH_FREETYPE_INCLUDE)
    target_include_directories(renpy-switch BEFORE PRIVATE ${SWITCH_FREETYPE_INCLUDE})
endif()

target_compile_options(renpy-switch PRIVATE
    $<$<COMPILE_LANGUAGE:C>:${C_FLAGS}>
    $<$<CONFIG:RELEASE>:${OPT_FLAGS}>
    $<$<CONFIG:RELWITHDEBINFO>:${OPT_FLAGS}>
)


target_link_libraries(renpy-switch
    ${DEVKITPRO}/portlibs/switch/lib/libpython3.13.a
    ${DEVKITPRO}/portlibs/switch/lib/libfribidi.a
    ${SWITCH_ASSIMP_PREFIX}/lib/libassimp.a
    m
    z
    PkgConfig::EGL
    PkgConfig::FREETYPE2
    PkgConfig::GLAPI
    PkgConfig::GLESV2
    PkgConfig::LIBAVCODEC
    PkgConfig::LIBAVFILTER
    PkgConfig::LIBAVFORMAT
    PkgConfig::LIBAVUTIL
    PkgConfig::LIBDRM_NOUVEAU
    PkgConfig::LIBSWRESAMPLE
    PkgConfig::LIBSWSCALE
    SDL3_image::SDL3_image-static
    SDL3::SDL3-static
    PkgConfig::HARFBUZZ
    # After harfbuzz, which calls into FreeType.
    ${SWITCH_FREETYPE_LIBS}
    PkgConfig::ZLIB
)

# ------------------------------------------------------------------------------
# ELF -> NSO
# ------------------------------------------------------------------------------
add_custom_command(
    TARGET renpy-switch
    POST_BUILD
    COMMAND ${DEVKITPRO}/tools/bin/elf2nso
            $<TARGET_FILE:renpy-switch>
            renpy-switch.nso
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
